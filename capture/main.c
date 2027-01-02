/******************************************************************************/
/* main.c  -- Initialization of components
 *
 * Copyright 2012-2017 AOL Inc. All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include "arkime.h"
#include "arkimefmt.h"
#include "siphash.h"
#include "gmodule.h"
#include <pwd.h>
#include <grp.h>
#include <errno.h>
#include <fcntl.h>
#include <sys/resource.h>
#ifdef _POSIX_MEMLOCK
#include <sys/mman.h>
#endif
#ifdef _POSIX_PRIORITY_SCHEDULING
#include <sched.h>
#endif
#include "pcap.h"
#include "arkimeconfig.h"

#ifndef BUILD_VERSION
#define BUILD_VERSION "unkn"
#endif
#include "nghttp2/nghttp2.h"
#include <errno.h>
#include <sys/stat.h>
#include <arpa/inet.h>
#include <openssl/rand.h>

/******************************************************************************/
ArkimeConfig_t         config;
GMainLoop             *mainLoop;
char                  *arkime_char_to_hex = "0123456789abcdef"; /* don't change case */
uint8_t                arkime_char_to_hexstr[256][3];
uint8_t                arkime_hex_to_char[256][256];
char                   arkime_ip_byte_lookup[256][4];
uint64_t               hashKey[2];  // SipHash key for session, keyed string and dedup hashing
LOCAL pthread_t        mainThread;

ArkimeThreadData_t     arkimeThreadData[ARKIME_MAX_PACKET_THREADS];

extern ArkimeWriterQueueLength arkime_writer_queue_length;

LOCAL ARKIME_LOCK_DEFINE(LOG);

/******************************************************************************/
LOCAL  gboolean showVersion    = FALSE;
LOCAL  gboolean useScheme      = TRUE;

#define FREE_LATER_AND 0x7FFF
LOCAL gboolean tests; // --tests
LOCAL int freeLaterFront;
LOCAL int freeLaterBack;
typedef struct {
    void              *ptr;
    GDestroyNotify     cb;
    uint32_t           sec;
} ArkimeFreeLater_t;
ArkimeFreeLater_t  freeLaterList[FREE_LATER_AND + 1];
ARKIME_LOCK_DEFINE(freeLaterList);

/******************************************************************************/
typedef struct {
    ArkimeNamedFunc cb;
    void *cbuw;
} ArkimeNamedFunc_t;

typedef struct {
    GPtrArray *funcs;
    uint16_t   id;
} ArkimeNamedInfo_t;

// 64 is the max because of the u64 arkime_has_named_func
#define MAX_NAMED_FUNCS  64
uint64_t                 arkime_has_named_func;
LOCAL uint16_t           namedFuncsMax = 0;
LOCAL ArkimeNamedInfo_t *namedFuncsArr[MAX_NAMED_FUNCS];
LOCAL GHashTable        *namedFuncsHash;
LOCAL ARKIME_LOCK_DEFINE(namedFuncs);

/******************************************************************************/
LOCAL gboolean arkime_debug_flag()
{
    config.debug++;
    config.quiet = 0;
    return TRUE;
}

/******************************************************************************/
LOCAL gboolean arkime_cmdline_option(const gchar *option_name, const gchar *input, gpointer UNUSED(data), GError **UNUSED(error))
{
    const char *equal = strchr(input, '=');
    if (!equal)
        CONFIGEXIT("The option %s requires a '=' in value '%s'", option_name, input);

    char *key = g_strndup(input, equal - input);
    char *value = g_strdup(equal + 1);

    if (!config.override) {
        config.override = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, g_free);
    }
    g_hash_table_insert(config.override, key, value);

    return TRUE;
}
/******************************************************************************/

LOCAL  GOptionEntry entries[] = {
    { "config",    'c',                    0, G_OPTION_ARG_FILENAME,       &config.configFile,    "Config file name, default '" CONFIG_PREFIX "/etc/config.ini'", NULL },
    { "pcapfile",  'r',                    0, G_OPTION_ARG_FILENAME_ARRAY, &config.pcapReadFiles, "Offline pcap file", NULL },
    { "pcapdir",   'R',                    0, G_OPTION_ARG_FILENAME_ARRAY, &config.pcapReadDirs,  "Offline pcap directory, all *.pcap files will be processed", NULL },
    { "command-socket",   0,               0, G_OPTION_ARG_FILENAME,       &config.commandSocket, "File path of command socket", NULL },
    { "command-wait",     0,               0, G_OPTION_ARG_NONE,           &config.commandWait,   "In offline pcap mode, wait for command shutdown before exiting", NULL },
    { "command",     0,                    0, G_OPTION_ARG_STRING_ARRAY,   &config.commandList,   "Command to run on startup", NULL },
    { "monitor",   'm',                    0, G_OPTION_ARG_NONE,           &config.pcapMonitor,   "Used with -R option monitors the directory for closed files", NULL },
    { "packetcnt",   0,                    0, G_OPTION_ARG_INT,            &config.pktsToRead,    "Number of packets to read from each offline file", NULL },
    { "delete",      0,                    0, G_OPTION_ARG_NONE,           &config.pcapDelete,    "In offline mode delete files once processed, requires --copy", NULL },
    { "skip",      's',                    0, G_OPTION_ARG_NONE,           &config.pcapSkip,      "Used with -R option and without --copy, skip files already processed", NULL },
    { "reprocess",   0,                    0, G_OPTION_ARG_NONE,           &config.pcapReprocess, "In offline mode reprocess files, use the same files table entry", NULL },
    { "recursive",   0,                    0, G_OPTION_ARG_NONE,           &config.pcapRecursive, "When in offline pcap directory mode, recurse sub directories", NULL },
    { "sorted",      0,                    0, G_OPTION_ARG_NONE,           &config.pcapSorted,    "When in offline pcap directory mode, sort files alphabetically before processing", NULL },
    { "followlinks", 0,                    0, G_OPTION_ARG_NONE,           &config.pcapFollowLinks, "When in offline pcap directory mode, follow symlinks, only use if untrusted users can't write the directories", NULL },
    { "node",      'n',                    0, G_OPTION_ARG_STRING,         &config.nodeName,      "Our node name, defaults to hostname.  Multiple nodes can run on same host", NULL },
    { "host",        0,                    0, G_OPTION_ARG_STRING,         &config.hostName,      "Override hostname, this is what remote viewers will use to connect", NULL },
    { "tag",       't',                    0, G_OPTION_ARG_STRING_ARRAY,   &config.extraTags,     "Extra tag to add to all packets, can be used multiple times", NULL },
    { "tags",        0, G_OPTION_FLAG_HIDDEN, G_OPTION_ARG_STRING_ARRAY,   &config.extraTags,     "Extra tag to add to all packets, can be used multiple times", NULL },
    { "filelist",  'F',                    0, G_OPTION_ARG_STRING_ARRAY,   &config.pcapFileLists, "File that has a list of pcap file names, 1 per line", NULL },
    { "op",          0,                    0, G_OPTION_ARG_STRING_ARRAY,   &config.extraOps,      "FieldExpr=Value to set on all sessions, can be used multiple times", NULL},
    { "option",    'o',                    0, G_OPTION_ARG_CALLBACK,       arkime_cmdline_option, "Key=Value to override config.ini", NULL },
    { "version",   'v',                    0, G_OPTION_ARG_NONE,           &showVersion,          "Show version number", NULL },
    { "debug",     'd', G_OPTION_FLAG_NO_ARG, G_OPTION_ARG_CALLBACK,       arkime_debug_flag,     "Turn on all debugging", NULL },
    { "quiet",     'q',                    0, G_OPTION_ARG_NONE,           &config.quiet,         "Turn off regular logging", NULL },
    { "copy",        0,                    0, G_OPTION_ARG_NONE,           &config.copyPcap,      "When in offline mode copy the pcap files into the pcapDir from the config file", NULL },
    { "dryrun",      0,                    0, G_OPTION_ARG_NONE,           &config.dryRun,        "dry run, nothing written to databases or filesystem", NULL },
    { "flush",       0,                    0, G_OPTION_ARG_NONE,           &config.flushBetween,  "In offline mode flush streams between files", NULL },
    { "nospi",       0, G_OPTION_FLAG_HIDDEN, G_OPTION_ARG_NONE,           &config.noSPI,         "no SPI data written to ES", NULL },
    { "tests",       0, G_OPTION_FLAG_HIDDEN, G_OPTION_ARG_NONE,           &tests,                "Output test suite information", NULL },
    { "nostats",     0, G_OPTION_FLAG_HIDDEN, G_OPTION_ARG_NONE,           &config.noStats,       "Don't send node stats", NULL },
    { "insecure",    0,                    0, G_OPTION_ARG_NONE,           &config.insecure,      "Disable certificate verification for https calls", NULL },
    { "nolockpcap",  0,                    0, G_OPTION_ARG_NONE,           &config.noLockPcap,    "Don't lock offline pcap files (ie., allow deletion)", NULL },
    { "ignoreerrors", 0, G_OPTION_FLAG_HIDDEN, G_OPTION_ARG_NONE,          &config.ignoreErrors,  "Ignore most errors and continue", NULL },
    { "dumpConfig",  0, G_OPTION_FLAG_HIDDEN, G_OPTION_ARG_NONE,           &config.dumpConfig,    "Display the config.", NULL },
    { "regressionTests", 0, G_OPTION_FLAG_HIDDEN, G_OPTION_ARG_NONE,       &config.regressionTests, "Regression Tests", NULL },
    { "scheme",      0,                    0, G_OPTION_ARG_NONE,           &useScheme,            "Use faster scheme mode for offline pcap processing", NULL },
    { "libpcap",     0, G_OPTION_FLAG_REVERSE, G_OPTION_ARG_NONE,          &useScheme,            "Use original libpcap mode for offline pcap processing", NULL },
    { "provider",    0, G_OPTION_FLAG_HIDDEN, G_OPTION_ARG_STRING,         &config.provider,      "Cloud provider", NULL },
    { "profile",     0,                    0, G_OPTION_ARG_STRING,         &config.profile,       "Authentication profile", NULL },
    { "norefresh",   0, G_OPTION_FLAG_HIDDEN, G_OPTION_ARG_NONE,           &config.noRefresh,     "Don't use OS/ES refresh ", NULL },
    { NULL,          0, 0,                                    0,           NULL, NULL, NULL }
};


/******************************************************************************/
LOCAL void free_args()
{
    g_free(config.nodeName);
    g_free(config.hostName);
    g_free(config.configFile);
    if (config.pcapReadFiles)
        g_strfreev(config.pcapReadFiles);
    if (config.pcapFileLists)
        g_strfreev(config.pcapFileLists);
    if (config.pcapReadDirs)
        g_strfreev(config.pcapReadDirs);
    if (config.extraTags)
        g_strfreev(config.extraTags);
    if (config.extraOps)
        g_strfreev(config.extraOps);
}
/******************************************************************************/
LOCAL void arkime_cmd_version(int UNUSED(argc), char UNUSED( * *argv), gpointer cc)
{
    extern char *curl_version(void);
    extern const char *MMDB_lib_version(void);
    extern const char *zlibVersion(void);
    extern const char *yaml_get_version_string(void);
    extern int magic_version(void);
    extern const char *OpenSSL_version(int);

    char buf[1024];
    BSB  bsb;

    BSB_INIT(bsb, buf, sizeof(buf));

    BSB_EXPORT_sprintf(bsb, "arkime-capture %s/%s session size=%d packet size=%d api=%d\n", PACKAGE_VERSION, BUILD_VERSION, (int)sizeof(ArkimeSession_t), (int)sizeof(ArkimePacket_t), ARKIME_API_VERSION);

    BSB_EXPORT_sprintf(bsb, "curl: %s\n", curl_version());
    BSB_EXPORT_sprintf(bsb, "glib2: %u.%u.%u\n", glib_major_version, glib_minor_version, glib_micro_version);
    BSB_EXPORT_sprintf(bsb, "libpcap: %s\n", pcap_lib_version());
    BSB_EXPORT_sprintf(bsb, "magic: %d.%02d\n", magic_version() / 100, magic_version() % 100);
    BSB_EXPORT_sprintf(bsb, "maxminddb: %s\n", MMDB_lib_version());
    BSB_EXPORT_sprintf(bsb, "openssl: %s\n", OpenSSL_version(0));
    BSB_EXPORT_sprintf(bsb, "yaml: %s\n", yaml_get_version_string());
    BSB_EXPORT_sprintf(bsb, "yara: %s\n", arkime_yara_version());
    BSB_EXPORT_sprintf(bsb, "zlib: %s\n", zlibVersion());
#ifdef HAVE_ZSTD
    extern unsigned ZSTD_versionNumber(void);
    unsigned zver = ZSTD_versionNumber();
    BSB_EXPORT_sprintf(bsb, "zstd: %u.%u.%u\n", zver / (100 * 100), (zver / 100) % 100, zver % 100);
#endif
    const nghttp2_info *ngver = nghttp2_version(0);
    BSB_EXPORT_sprintf(bsb, "nghttp2: %s\n", ngver->version_str);

#ifdef HAVE_PYTHON
    const char *Py_GetVersion();
    BSB_EXPORT_sprintf(bsb, "python: %s\n", Py_GetVersion());
#endif
#ifdef HAVE_LIBXDP
    // libxdp has no runtime version call, this is what capture was built against
    BSB_EXPORT_sprintf(bsb, "libxdp: %s\n", LIBXDP_VERSION);
#endif
#ifdef HAVE_LIBPQ
    extern int PQlibVersion(void);
    BSB_EXPORT_sprintf(bsb, "libpq: %d.%d\n", PQlibVersion() / 10000, PQlibVersion() % 10000);
#endif
    BSB_EXPORT_sprintf(bsb, "compiler: %s\n", __VERSION__);

    arkime_command_respond(cc, buf, BSB_LENGTH(bsb));
}
/******************************************************************************/
LOCAL void arkime_cmd_shutdown(int UNUSED(argc), char UNUSED( * *argv), gpointer UNUSED(cc))
{
    arkime_quit();
}
/******************************************************************************/
// Format an epoch timestamp for perf-stats, as the raw number or as a local
// date/time with --human, buf must be at least ARKIME_PERF_TIME_LEN bytes
const char *arkime_perf_time(char *buf, time_t t, gboolean human)
{
    if (!human) {
        snprintf(buf, ARKIME_PERF_TIME_LEN, "%ld", (long)t);
    } else if (t == 0) {
        snprintf(buf, ARKIME_PERF_TIME_LEN, "-");
    } else {
        struct tm tm;
        localtime_r(&t, &tm);
        strftime(buf, ARKIME_PERF_TIME_LEN, "%Y-%m-%d %H:%M:%S", &tm);
    }
    return buf;
}
/******************************************************************************/
/* Dump internal counters, queue depths and table sizes for performance
 * debugging. Everything is read racily from the main thread without locks,
 * the same as packet-stats, so the numbers are a snapshot and not consistent
 * with each other. The only packet thread pointer followed is the oldest
 * session of each sessionsQ for the idle column, the same as the packet log. */
LOCAL void arkime_cmd_perf_stats(int argc, char **argv, gpointer cc)
{
    gboolean all = FALSE;
    gboolean human = FALSE;
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--all") == 0) {
            all = TRUE;
        } else if (strcmp(argv[i], "--human") == 0) {
            human = TRUE;
        } else {
            arkime_command_respond(cc, "Usage: perf-stats [--all] [--human]\n", -1);
            return;
        }
    }
    char timeBuf[ARKIME_PERF_TIME_LEN];

    GString *out = g_string_sized_new(16384);

    uint64_t memBytes = 0;
    float    memPercent = 0;
    arkime_db_memory_info(TRUE, &memBytes, &memPercent);

    struct timespec now;
    clock_gettime(CLOCK_REALTIME_COARSE, &now);

    g_string_append(out, "== general ==\n");
    g_string_append_printf(out, "%-18s %s\n", "version:", PACKAGE_VERSION);
    g_string_append_printf(out, "%-18s %s\n", "now:", arkime_perf_time(timeBuf, now.tv_sec, human));
    g_string_append_printf(out, "%-18s %d\n", "packetThreads:", config.packetThreads);
    g_string_append_printf(out, "%-18s %s\n", "quitting:", config.quitting ? "yes" : "no");
    g_string_append_printf(out, "%-18s %" PRIu64 " bytes (%.2f%% of system)\n", "memory:", memBytes, memPercent);
    // Function pointers are NULL until the writer is initialized, which --command-wait lets us run before
    g_string_append_printf(out, "%-18s %u\n", "writerQueue:", arkime_writer_queue_length ? arkime_writer_queue_length() : 0);
    g_string_append_printf(out, "%-18s %d\n", "freeLaterQueue:", (freeLaterBack - freeLaterFront) & FREE_LATER_AND);

    arkime_packet_perf_stats(out, human);
    arkime_session_perf_stats(out, all);
    arkime_pq_perf_stats(out, human);
    arkime_dedup_perf_stats(out, all);
    arkime_http_perf_stats(out);

    g_string_append(out, "perf-stats done\n");
    arkime_command_respond(cc, out->str, out->len);
    g_string_free(out, TRUE);
}
/******************************************************************************/
LOCAL void parse_args(int argc, char **argv)
{
    GError *error = NULL;
    GOptionContext *context;

    extern char *curl_version(void);
    extern int magic_version(void);
    extern const char *OpenSSL_version(int);
    extern const char *MMDB_lib_version(void);
    extern const char *zlibVersion(void);
    extern const char *yaml_get_version_string(void);

    context = g_option_context_new("- capture");
    g_option_context_add_main_entries(context, entries, NULL);
    if (!g_option_context_parse(context, &argc, &argv, &error)) {
        g_print("option parsing failed: %s\n", arkime_gerror_message(error));
        exit(1);
    }

    g_option_context_free(context);

    config.pcapReadOffline = (config.pcapReadFiles || config.pcapReadDirs || config.pcapFileLists);

    if (!config.configFile) {
        config.configFile = g_strdup(CONFIG_PREFIX "/etc/config.ini");
        config.noConfigOption = 1;
    }

    if (showVersion || config.debug) {
        printf("arkime-capture %s/%s session size=%d packet size=%d api=%d\n", PACKAGE_VERSION, BUILD_VERSION, (int)sizeof(ArkimeSession_t), (int)sizeof(ArkimePacket_t), ARKIME_API_VERSION);
    }

    if (showVersion) {
        printf("curl: %s\n", curl_version());
        printf("glib2: %u.%u.%u\n", glib_major_version, glib_minor_version, glib_micro_version);
        printf("libpcap: %s\n", pcap_lib_version());
        printf("magic: %d.%02d\n", magic_version() / 100, magic_version() % 100);
        printf("maxminddb: %s\n", MMDB_lib_version());
        printf("openssl: %s\n", OpenSSL_version(0));
        printf("yaml: %s\n", yaml_get_version_string());
        printf("yara: %s\n", arkime_yara_version());
        printf("zlib: %s\n", zlibVersion());
#ifdef HAVE_ZSTD
        extern unsigned ZSTD_versionNumber(void);
        unsigned zver = ZSTD_versionNumber();
        printf("zstd: %u.%u.%u\n", zver / (100 * 100), (zver / 100) % 100, zver % 100);
#endif
        const nghttp2_info *ngver = nghttp2_version(0);
        printf("nghttp2: %s\n", ngver->version_str);

#ifdef HAVE_PYTHON
        const char *Py_GetVersion();
        printf("python: %s\n", Py_GetVersion());
#endif
#ifdef HAVE_LIBXDP
        // libxdp has no runtime version call, this is what capture was built against
        printf("libxdp: %s\n", LIBXDP_VERSION);
#endif
#ifdef HAVE_LIBPQ
        extern int PQlibVersion(void);
        printf("libpq: %d.%d\n", PQlibVersion() / 10000, PQlibVersion() % 10000);
#endif
        printf("compiler: %s\n", __VERSION__);

        exit(0);
    }

    if (glib_major_version !=  GLIB_MAJOR_VERSION ||
        glib_minor_version !=  GLIB_MINOR_VERSION ||
        glib_micro_version !=  GLIB_MICRO_VERSION) {

        LOG("WARNING - glib compiled %d.%d.%d vs linked %u.%u.%u",
            GLIB_MAJOR_VERSION, GLIB_MINOR_VERSION, GLIB_MICRO_VERSION,
            glib_major_version, glib_minor_version, glib_micro_version);
    }


    if (!config.hostName) {
        config.hostName = malloc(256);
        gethostname(config.hostName, 256);
        config.hostName[255] = 0; // gethostname doesn't NUL terminate on truncation
        const char *dot = strchr(config.hostName, '.');
        if (!dot) {
            char domainname[256];
            domainname[255] = 0; // getdomainname doesn't NUL terminate on truncation
            if (getdomainname(domainname, 255) == 0 && strlen(domainname) > 0 && strcmp(domainname, "(none)") != 0) {
                g_strlcat(config.hostName, ".", 255);
                g_strlcat(config.hostName, domainname, 255);
            } else {
                LOG("WARNING - gethostname doesn't return a fully qualified name and getdomainname failed, this may cause issues when viewing pcaps, use the --host option - %s", config.hostName);
            }
        }
    }

    if (!config.nodeName) {
        config.nodeName = g_strdup(config.hostName);
        char *dot = strchr(config.nodeName, '.');
        if (dot) {
            *dot = 0;
        }
    }

    if (config.debug) {
        LOG("debug = %d", config.debug);
        LOG("nodeName = %s", config.nodeName);
        LOG("hostName = %s", config.hostName);
    }

    if (tests) {
        // The same as --dryrun -o dbUrl=tests://, the tests db prints every session
        config.dryRun = 1;
        config.testsDb = 1;
        // Same session to packet thread assignment every run so output is reproducible
        memset(hashKey, 0, sizeof(hashKey));
    }

    if (config.pcapSkip && config.copyPcap) {
        printf("Can't skip and copy pcap files\n");
        exit(1);
    }

    if (config.pcapDelete && !config.copyPcap) {
        printf("--delete requires --copy\n");
        exit(1);
    }

    if (config.commandList)
        config.pcapReadOffline = 1;

    if ((config.pcapMonitor || config.commandWait) && config.commandSocket) {
        config.pcapReadOffline = 1;
    }

    if (config.copyPcap && !config.pcapReadOffline) {
        printf("--copy requires -r or -R\n");
        exit(1);
    }

    if (config.pcapMonitor && !config.pcapReadDirs && !config.commandSocket && !config.commandList) {
        printf("Must specify directories to monitor with -R\n");
        exit(1);
    }

    if (config.pcapSorted && config.pcapMonitor) {
        printf("--sorted cannot be used with --monitor\n");
        exit(1);
    }

    if (config.pcapReadFiles) {
        for (int i = 0; config.pcapReadFiles[i]; i++) {
            if (strcmp("-", config.pcapReadFiles[i]) == 0 && !config.copyPcap) {
                printf("-r - requires --copy be used\n");
                exit(1);
            }
        }
    }
}
/******************************************************************************/
void arkime_free_later(void *ptr, GDestroyNotify cb)
{
    if (!ptr)
        return;

    struct timespec currentTime;
    clock_gettime(CLOCK_MONOTONIC_COARSE, &currentTime);

    ARKIME_LOCK(freeLaterList);
    if (((freeLaterBack + 1) & FREE_LATER_AND) == freeLaterFront) {
        freeLaterList[freeLaterFront].cb(freeLaterList[freeLaterFront].ptr);
        freeLaterFront = (freeLaterFront + 1) & FREE_LATER_AND;
    }
    int back = freeLaterBack;
    freeLaterBack = (freeLaterBack + 1) & FREE_LATER_AND;
    freeLaterList[back].sec = currentTime.tv_sec + 7;
    freeLaterList[back].ptr = ptr;
    freeLaterList[back].cb  = cb;
    ARKIME_UNLOCK(freeLaterList);
}
/******************************************************************************/
LOCAL gboolean arkime_free_later_check(gpointer UNUSED(user_data))
{
    if (freeLaterFront == freeLaterBack)
        return TRUE;

    struct timespec currentTime;
    clock_gettime(CLOCK_MONOTONIC_COARSE, &currentTime);
    ARKIME_LOCK(freeLaterList);
    while (freeLaterFront != freeLaterBack &&
           freeLaterList[freeLaterFront].sec < currentTime.tv_sec) {
        freeLaterList[freeLaterFront].cb(freeLaterList[freeLaterFront].ptr);
        freeLaterFront = (freeLaterFront + 1) & FREE_LATER_AND;
    }
    ARKIME_UNLOCK(freeLaterList);
    return G_SOURCE_CONTINUE;
}
/******************************************************************************/
LOCAL void arkime_free_later_init()
{
    g_timeout_add_seconds(1, arkime_free_later_check, 0);
}

/******************************************************************************/
LOCAL void controlc(int UNUSED(sig))
{
    signal(SIGINT, exit); // Double Control-C quits right away
    LOG("Control-C");
    arkime_quit();
}
/******************************************************************************/
LOCAL void terminate(int UNUSED(sig))
{
    signal(SIGTERM, exit); // Double terminate quits right away
    LOG("Terminate");
    arkime_quit();
}
/******************************************************************************/
LOCAL void reload(int UNUSED(sig))
{
    arkime_plugins_reload();
}
/******************************************************************************/
/* Open a per-node state file under the configured `stateDir` (default "/tmp")
 * using O_NOFOLLOW so an attacker can't redirect Arkime's writes through a
 * pre-placed symlink.  `name` is the basename of the file (typically
 * "<nodeName>.<suffix>"); `mode` must be "r" or "w" (binary modes accepted).
 *
 * Read mode returns NULL silently if the file does not yet exist; other
 * failures are logged.  Write mode creates the file with mode 0600 and
 * truncates it.
 */
FILE *arkime_state_file_open(const char *name, const char *mode)
{
    static const char *stateDir = NULL;
    if (!stateDir) {
        stateDir = arkime_config_str(NULL, "stateDir", "/tmp");
    }

    char path[PATH_MAX];
    int  plen = snprintf(path, sizeof(path), "%s/%s", stateDir, name);
    if (plen <= 0 || plen >= (int)sizeof(path)) {
        LOG("ERROR - state file path too long for `%s/%s`", stateDir, name);
        return NULL;
    }

    int flags;
    if (mode[0] == 'w') {
        flags = O_WRONLY | O_CREAT | O_TRUNC | O_NOFOLLOW | O_CLOEXEC;
    } else if (mode[0] == 'r') {
        flags = O_RDONLY | O_NOFOLLOW | O_CLOEXEC;
    } else {
        LOG("ERROR - unsupported mode `%s` for state file `%s`", mode, path);
        return NULL;
    }

    int fd = open(path, flags, 0600);
    if (fd < 0) {
        if (errno == ENOENT && mode[0] == 'r') {
            return NULL;
        }
        LOG("ERROR - Couldn't open state file `%s` (%s): %s", path, mode, strerror(errno));
        return NULL;
    }

    // stateDir defaults to /tmp, so don't trust a file another user could have planted
    if (mode[0] == 'r') {
        struct stat st;
        if (fstat(fd, &st) != 0 || !S_ISREG(st.st_mode) ||
            (st.st_uid != geteuid() && st.st_uid != 0) ||
            (st.st_mode & (S_IWGRP | S_IWOTH))) {
            LOG("WARNING - Ignoring state file `%s`, it must be a regular file owned by this user or root and not group or world writable", path);
            close(fd);
            return NULL;
        }
    }

    FILE *fp = fdopen(fd, mode);
    if (!fp) {
        LOG("ERROR - fdopen failed for state file `%s`: %s", path, strerror(errno));
        close(fd);
        return NULL;
    }
    return fp;
}
/******************************************************************************/
void arkime_check_file_permissions(const char *filename)
{
    char                 path[PATH_MAX];
    struct stat          stats;
    const char          *token;
    char                *save_ptr;
    char                 tmpFilename[PATH_MAX];

    if (strlen(filename) >= PATH_MAX) {
        // filename bigger than path buffer, skip check
        return;
    }

    if ((config.dropUser == NULL) && (config.dropGroup == NULL)) {
        // drop.User,Group not defined -- skip check
        return;
    }
    if (strncmp(filename, "/", 1) != 0) {
        LOG("WARNING - using a relative path may make pcap inaccessible to viewer");
        return;
    }

    path[0] = 0;

    // process copy of filename given strtok_r changes arg
    g_strlcpy(tmpFilename, filename, sizeof(tmpFilename));

    token = strtok_r(tmpFilename, "/", &save_ptr);

    while (token != NULL) {
        g_strlcat(path, "/", sizeof(path));
        g_strlcat(path, token, sizeof(path));

        if (stat(path, &stats) != -1) {
            const struct group  *gr = getgrgid(stats.st_gid);
            const struct passwd *pw = getpwuid(stats.st_uid);

            if (stats.st_mode & S_IROTH) {
                // world readable
            } else if ((stats.st_mode & S_IRGRP) && config.dropGroup && gr && (strcmp(config.dropGroup, gr->gr_name) == 0)) {
                // group readable and dropGroup matches file group
                // TODO compare group id values as opposed to group name
            } else if ((stats.st_mode & S_IRUSR) && config.dropUser && pw && (strcmp(config.dropUser, pw->pw_name) == 0)) {
                // user readable and dropUser matches file user
                // TODO compare user id values as opposed to user name
            } else
                LOG("WARNING - permission issues with %s might make pcap inaccessible to viewer", path);
        } else
            LOG("WARNING - Can't stat %s.  Pcap might not be accessible to viewer", path);

        token = strtok_r(NULL, "/", &save_ptr);
    }
}
/******************************************************************************/
uint32_t arkime_get_next_prime(uint32_t v)
{
    static uint32_t primes[] = {1009, 10007, 49999, 99991, 199799, 400009, 500009, 732209,
                                1092757, 1299827, 1500007, 1987411, 2999999, 4000037,
                                5000011, 6000011, 7000003, 8000009, 9000011, 10000019,
                                11000027, 12000017, 13000027, 14000029, 15000017, 16000057,
                                17000023, 18000041, 19000013, 20000003, 21000037, 22000001,
                                0
                               };

    int p;
    for (p = 0; primes[p]; p++) {
        if (primes[p] > v)
            return primes[p];
    }
    return primes[p - 1];
}
/******************************************************************************/
// newline is what to use for a newline, NULL escapes it like the other control characters
LOCAL void arkime_escape_control_append(GString *out, const char *str, const char *newline)
{
    const char *end = str + strlen(str);
    while (str < end) {
        const uint8_t ch = *str;
        if (ch == '\n' && newline) {
            g_string_append(out, newline);
            str++;
            continue;
        }
        if ((ch >= 0x20 && ch < 0x7f) || (ch == '\t' && newline)) {
            g_string_append_c(out, ch);
            str++;
            continue;
        }
        if (ch >= 0x80) {
            const gunichar uc = g_utf8_get_char_validated(str, end - str);
            // U+0080 to U+009F are control characters too, U+2028 and U+2029 are line breaks
            if (uc != (gunichar) - 1 && uc != (gunichar) - 2 && uc >= 0xa0 && uc != 0x2028 && uc != 0x2029) {
                const char *next = g_utf8_next_char(str);
                g_string_append_len(out, str, next - str);
                str = next;
                continue;
            }
        }
        g_string_append_printf(out, "\\x%02x", ch);
        str++;
    }
}
/******************************************************************************/
char *arkime_escape_control(const char *str)
{
    GString *out = g_string_new(NULL);
    arkime_escape_control_append(out, str, NULL);
    return g_string_free(out, FALSE);
}
/******************************************************************************/
// A message can have more lines, they start with a tab so they can't look like another message
void arkime_log(const char *file, int line, const char *func, const char *fmt, ...)
{
    va_list args;
    va_start(args, fmt);
    char *msg = g_strdup_vprintf(fmt, args);
    va_end(args);

    // Newlines at the end stay as they are
    int len = strlen(msg);
    int newlines = 0;
    while (len > 0 && msg[len - 1] == '\n') {
        msg[--len] = 0;
        newlines++;
    }

    GString *out = g_string_sized_new(len + 100);
    arkime_escape_control_append(out, msg, "\n\t");
    g_free(msg);
    for (int i = 0; i <= newlines; i++)
        g_string_append_c(out, '\n');

    ARKIME_LOCK(LOG);
    time_t t = time(NULL);
    char   b[26];
    printf("%15.15s %s:%d %s(): ", ctime_r(&t, b) + 4, file, line, func);
    fwrite(out->str, 1, out->len, stdout);
    fflush(stdout);
    ARKIME_UNLOCK(LOG);
    g_string_free(out, TRUE);
}
/******************************************************************************/
// https://graphics.stanford.edu/~seander/bithacks.html#RoundUpPowerOf2
uint32_t arkime_get_next_powerof2(uint32_t v)
{
    v--;
    v |= v >> 1;
    v |= v >> 2;
    v |= v >> 4;
    v |= v >> 8;
    v |= v >> 16;
    v++;
    return v;
}
/******************************************************************************/
const uint8_t *arkime_js0n_get(const uint8_t *data, uint32_t len, const char *key, uint32_t *olen)
{
    uint32_t key_len = strlen(key);
    uint32_t out[4 * 100]; // Can have up to 100 elements at any level

    *olen = 0;
    int rc;
    if ((rc = js0n(data, len, out, sizeof(out))) != 0) {
        LOG("ERROR - Parse error %d for >%s< in >%.*s<\n", rc, key, len, data);
        fflush(stdout);
        return 0;
    }

    // js0n doesn't enforce key:value pairs, so an odd token count puts the terminator at out[i + 2]
    for (int i = 0; out[i] && out[i + 2]; i += 4) {
        if (out[i + 1] == key_len && memcmp(key, data + out[i], key_len) == 0) {
            *olen = out[i + 3];
            return data + out[i + 2];
        }
    }
    return 0;
}
/******************************************************************************/
const uint8_t *arkime_js0n_get_path(const uint8_t *data, uint32_t len, const char **keys, uint32_t *olen)
{
    for (int k = 0; keys[k]; k++) {
        data = arkime_js0n_get(data, len, keys[k], &len);
        if (!data) {
            if (config.debug > 2)
                LOG("Couldn't find key %s", keys[k]);
            return 0;
        }
    }
    *olen = len;
    return data;
}
/******************************************************************************/
char *arkime_js0n_get_str(const uint8_t *data, uint32_t len, const char *key)
{
    uint32_t           value_len;
    const uint8_t     *value = 0;

    value = arkime_js0n_get(data, len, key, &value_len);
    if (!value)
        return NULL;
    return g_strndup((gchar *)value, value_len);
}
/******************************************************************************/
const char *arkime_memstr(const char *haystack, int haysize, const char *needle, int needlesize)
{
    const char *p;

    // Like memmem, and the memchr below would look 1 byte past the end
    if (needlesize <= 0)
        return haystack;

    while (haysize >= needlesize && (p = memchr(haystack, *needle, haysize - needlesize + 1))) {
        if (memcmp(p, needle, needlesize) == 0)
            return p;
        haysize -= (p - haystack + 1);
        haystack = p + 1;
    }
    return NULL;
}
/******************************************************************************/
const char *arkime_memcasestr(const char *haystack, int haysize, const char *needle, int needlesize)
{
    if (needlesize > haysize)
        return NULL;

    const char *p;
    const char *end = haystack + haysize - needlesize;
    const char firstNeedle = needle[0];

    for (p = haystack; p <= end; p++) {
        if (tolower((uint8_t)p[0]) != firstNeedle)
            continue;
        int i;
        for (i = 1; i < needlesize; i++) {
            if (tolower((uint8_t)p[i]) != needle[i]) {
                break;
            }
        }
        if (i == needlesize)
            return p;
    }
    return NULL;
}
/******************************************************************************/
// GLib error messages use curly quotes, log them with plain ones
const char *arkime_gerror_message(const GError *error)
{
    if (!error || !error->message)
        return "unknown error";

    char *in = error->message;
    char *out = error->message;
    while (*in) {
        if ((uint8_t)in[0] == 0xe2 && (uint8_t)in[1] == 0x80 && (uint8_t)in[2] >= 0x98 && (uint8_t)in[2] <= 0x9d) {
            *out++ = ((uint8_t)in[2] <= 0x9b) ? '\'' : '"';
            in += 3;
        } else {
            *out++ = *in++;
        }
    }
    *out = 0;
    return error->message;
}
/******************************************************************************/
gboolean arkime_string_add(void *hashv, char *string, gpointer uw, gboolean copy)
{
    ArkimeStringHash_t *hash = hashv;
    ArkimeString_t *hstring;

    HASH_FIND(s_, *hash, string, hstring);
    if (hstring) {
        hstring->uw = uw;
        return FALSE;
    }

    hstring = ARKIME_TYPE_ALLOC0(ArkimeString_t);
    if (copy) {
        hstring->str = g_strdup(string);
    } else {
        hstring->str = string;
    }
    hstring->len = strlen(string);
    hstring->uw = uw;
    HASH_ADD(s_, *hash, hstring->str, hstring);
    return TRUE;
}
/******************************************************************************/
/* Fast unkeyed hash, strings can be crafted to collide. Use it for tables with
 * a small fixed number of buckets or whose contents come from config. A large
 * table that traffic adds to should use arkime_string_hash_keyed.
 */
SUPPRESS_UNSIGNED_INTEGER_OVERFLOW
uint32_t arkime_string_hash(const void *key)
{
    const uint8_t *p = (uint8_t *)key;
    uint32_t n = 0;
    while (*p) {
        n = (n << 5) - n + *p;
        p++;
    }

    return n;
}
/******************************************************************************/
SUPPRESS_UNSIGNED_INTEGER_OVERFLOW
uint32_t arkime_string_hash_len(const void *key, int len)
{
    const uint8_t *p = (uint8_t *)key;
    uint32_t n = 0;
    while (len) {
        n = (n << 5) - n + *p;
        p++;
        len--;
    }

    return n;
}
/******************************************************************************/
/* Keyed SipHash-1-3, so strings from traffic can't be crafted to all land in
 * the same hash bucket. Slower than arkime_string_hash for short strings.
 */
uint32_t arkime_string_hash_keyed(const void *key)
{
    return (uint32_t)arkime_siphash(hashKey, key, (int)strlen(key));
}
/******************************************************************************/
uint32_t arkime_string_hash_keyed_len(const void *key, int len)
{
    return (uint32_t)arkime_siphash(hashKey, key, len);
}
/******************************************************************************/
// Like ArkimeConfig.isLoopbackHost, host is localhost, 127.x.x.x or ::1, with or without []
gboolean arkime_is_loopback_host(const char *host)
{
    struct in_addr  addr4;
    struct in6_addr addr6;
    char            buf[INET6_ADDRSTRLEN + 2];

    if (!host || !host[0])
        return FALSE;

    if (g_ascii_strcasecmp(host, "localhost") == 0)
        return TRUE;

    if (inet_pton(AF_INET, host, &addr4) == 1)
        return (ntohl(addr4.s_addr) >> 24) == 127;

    const int len = strlen(host);
    if (len > 2 && host[0] == '[' && host[len - 1] == ']' && len - 2 < (int)sizeof(buf)) {
        memcpy(buf, host + 1, len - 2);
        buf[len - 2] = 0;
        host = buf;
    }
    return inet_pton(AF_INET6, host, &addr6) == 1 && IN6_IS_ADDR_LOOPBACK(&addr6);
}

/******************************************************************************/
int arkime_string_cmp(const void *keyv, const void *elementv)
{
    const char *key = (char *)keyv;
    const ArkimeString_t *element = (ArkimeString_t *)elementv;

    return strcmp(key, element->str) == 0;
}
/******************************************************************************/
int arkime_string_ncmp(const void *keyv, const void *elementv)
{
    const char *key = (char *)keyv;
    const ArkimeString_t *element = (ArkimeString_t *)elementv;

    return strncmp(key, element->str, element->len) == 0;
}
/******************************************************************************/
uint32_t arkime_int_hash(const void *key)
{
    return GPOINTER_TO_UINT(key);
}

/******************************************************************************/
int arkime_int_cmp(const void *keyv, const void *elementv)
{
    uint32_t key = (uint32_t)((long)keyv);
    const ArkimeInt_t *element = (ArkimeInt_t *)elementv;

    return key == element->i_hash;
}
/******************************************************************************/
int arkime_atoin(const char *str, int len)
{
    int64_t result = 0;
    int sign = 1;
    int i = 0;

    while (i < len && isspace((uint8_t)str[i]))
        i++;

    if (i >= len)
        return 0;

    if (str[i] == '-') {
        sign = -1;
        i++;
    } else if (str[i] == '+') {
        i++;
    }

    while (i < len && isdigit((uint8_t)str[i])) {
        if (result <= UINT32_MAX)
            result = result * 10 + (str[i] - '0');
        i++;
    }

    // Some callers want a uint32_t, so only stop at UINT32_MAX
    if (sign < 0)
        return (int)MAX(-result, INT32_MIN);
    return (int)MIN(result, UINT32_MAX);
}
/******************************************************************************/
typedef struct {
    ArkimeWatchFd_func  func;
    gpointer            data;
} ArkimeWatchFd_t;

/******************************************************************************/
LOCAL void arkime_gio_destroy(gpointer data)
{
    g_free(data);
}
/******************************************************************************/
LOCAL gboolean arkime_gio_invoke(GIOChannel *source, GIOCondition condition, gpointer data)
{
    ArkimeWatchFd_t *watch = data;

    return watch->func(g_io_channel_unix_get_fd(source), condition, watch->data);
}

/******************************************************************************/
gint arkime_watch_fd(gint fd, GIOCondition cond, ArkimeWatchFd_func func, gpointer data)
{

    ArkimeWatchFd_t *watch = g_new0(ArkimeWatchFd_t, 1);
    watch->func = func;
    watch->data = data;

    GIOChannel *channel = g_io_channel_unix_new(fd);

    gint id =  g_io_add_watch_full(channel, G_PRIORITY_DEFAULT, cond, arkime_gio_invoke, watch, arkime_gio_destroy);

    g_io_channel_unref(channel);
    return id;
}

/******************************************************************************/
LOCAL void arkime_drop_privileges()
{
    if (getuid() != 0)
        return;

    if (config.dropGroup) {
        struct group   *grp;
        grp = getgrnam(config.dropGroup);
        if (!grp) {
            CONFIGEXIT("Group '%s' not found", config.dropGroup);
        }

        if (setgid(grp->gr_gid) != 0) {
            CONFIGEXIT("Couldn't change group - %s", strerror(errno));
        }
    }

    if (config.dropUser) {
        struct passwd   *usr;
        usr = getpwnam(config.dropUser);
        if (!usr) {
            CONFIGEXIT("User '%s' not found", config.dropUser);
        }

        if (setuid(usr->pw_uid) != 0) {
            CONFIGEXIT("Couldn't change user - %s", strerror(errno));
        }
    }


}
/******************************************************************************/
LOCAL  ArkimeCanQuitFunc  canQuitFuncs[20];
LOCAL  const char        *canQuitNames[20];
LOCAL  int                canQuitFuncsNum;
LOCAL  time_t             quitStart;

void arkime_add_can_quit(ArkimeCanQuitFunc func, const char *name)
{
    if (canQuitFuncsNum >= 20) {
        LOGEXIT("ERROR - Can't add canQuitFunc");
    }
    canQuitFuncs[canQuitFuncsNum] = func;
    canQuitNames[canQuitFuncsNum] = name;
    canQuitFuncsNum++;
}
/******************************************************************************/
/*
 * Don't actually end main loop until all the various pieces are done
 */
LOCAL gboolean arkime_quit_gfunc(gpointer UNUSED(user_data))
{
    LOCAL gboolean readerExit   = TRUE;
    LOCAL gboolean writerExit   = TRUE;

// On the first run shutdown reader and sessions
    if (readerExit) {
        readerExit = FALSE;
        if (arkime_reader_stop)
            arkime_reader_stop();
        // Datagrams still waiting won't be completed now, their packets go to the tunnel's own
        // session or are saved as unknown ip, session exit waits for them to be processed. For a live reader
        // this is not one of its threads, so Python reader callbacks don't run for these packets.
        arkime_packet_frags_flush(TRUE);
        arkime_session_exit();
        if (config.debug)
            LOG("Read exit finished");
        return G_SOURCE_CONTINUE;
    }

// Wait for all the can quits to signal all clear. The DB is asked before the packet threads, so a
// session saved while the others are asked would never be sent. Once a sweep is clear nothing is
// left to save another, a second sweep sees anything saved during the first.
    for (int sweep = 0; sweep < 2; sweep++) {
        for (int i = 0; i < canQuitFuncsNum; i++) {
            int val = canQuitFuncs[i]();
            if (val != 0) {
                if (config.debug && canQuitNames[i]) {
                    LOG("Can't quit, %s is %d", canQuitNames[i], val);
                } else if (canQuitNames[i]) {
                    // Say what a slow exit is waiting on, even without --debug
                    struct timespec now;
                    clock_gettime(CLOCK_MONOTONIC, &now);
                    if (now.tv_sec - quitStart >= 30)
                        LOG_RATE(30, "Still waiting to quit after %lds, %s is %d", (long)(now.tv_sec - quitStart), canQuitNames[i], val);
                }
                return G_SOURCE_CONTINUE;
            }
        }
    }

// Once all clear stop the writer and wait for all clears again
    if (writerExit) {
        writerExit = FALSE;
        if (!config.dryRun && config.copyPcap) {
            arkime_writer_exit();
            if (config.debug)
                LOG("Write exit finished");
            return G_SOURCE_CONTINUE;
        }
    }

    // Can stop the packet threads and exit python
    arkime_packet_exit();
    arkime_python_exit();

// Can quit the main loop now
    g_main_loop_quit(mainLoop);
    return G_SOURCE_REMOVE;
}
/******************************************************************************/
void arkime_quit()
{
    if (config.quitting)
        return;

    if (config.debug)
        LOG("Quitting");

    config.quitting = TRUE;
    struct timespec now;
    clock_gettime(CLOCK_MONOTONIC, &now);
    quitStart = now.tv_sec;
    // Offline runs are often run over and over, don't sit idle at each exit
    g_timeout_add(config.pcapReadOffline ? 10 : 100, arkime_quit_gfunc, 0);
}
/******************************************************************************/
/*
 * Don't actually init nids/pcap until all the pre tags are loaded.
 * CONTINUE - call again in 1ms
 */
LOCAL gboolean arkime_ready_gfunc(gpointer UNUSED(user_data))
{
    // Don't read packets until the startup writes are done. The cluster db can be a different database
    // than the sessions one, and while it is still busy with the new fields it drops droppable writes,
    // like the update that finishes each of the first files.
    if (arkime_db_queue_length() || arkime_db_cluster_queue_length())
        return G_SOURCE_CONTINUE;

    if (config.debug)
        LOG("maxDbField = %d minInternalField = %d", config.maxDbField, config.minInternalField);

    if (config.pcapReadOffline) {
        if (config.dryRun || !config.copyPcap) {
            arkime_writers_start("inplace");
        } else {
            arkime_writers_start(NULL);
        }

    } else {
        if (config.dryRun) {
            arkime_writers_start("null");
        } else {
            arkime_writers_start(NULL);
        }
    }
    arkime_command_start();
    arkime_readers_start();
    if (!config.pcapReadOffline && fileInfo[0].numInterfaces == 0)
        LOGEXIT("ERROR - Reader didn't call arkime_packet_set_interface");
    return G_SOURCE_REMOVE;
}
/******************************************************************************/
LOCAL void arkime_hex_init()
{
    for (int i = 0; i < 16; i++) {
        for (int j = 0; j < 16; j++) {
            arkime_hex_to_char[(uint8_t)arkime_char_to_hex[i]][(uint8_t)arkime_char_to_hex[j]] = i << 4 | j;
            arkime_hex_to_char[toupper(arkime_char_to_hex[i])][(uint8_t)arkime_char_to_hex[j]] = i << 4 | j;
            arkime_hex_to_char[(uint8_t)arkime_char_to_hex[i]][toupper(arkime_char_to_hex[j])] = i << 4 | j;
            arkime_hex_to_char[toupper(arkime_char_to_hex[i])][toupper(arkime_char_to_hex[j])] = i << 4 | j;
        }
    }

    for (int i = 0; i < 256; i++) {
        arkime_char_to_hexstr[i][0] = arkime_char_to_hex[(i >> 4) & 0xf];
        arkime_char_to_hexstr[i][1] = arkime_char_to_hex[i & 0xf];
    }

    // Initialize IPv4 byte lookup table for fast conversion
    for (int i = 0; i < 256; i++) {
        snprintf(arkime_ip_byte_lookup[i], sizeof(arkime_ip_byte_lookup[i]), "%hhu", (unsigned char)i);
    }
}
/******************************************************************************/
char *arkime_ip4tostr(uint32_t ip, char *str, int len)
{
    char *end = str + len - 1;

    const char *s = arkime_ip_byte_lookup[ip & 0xff];
    while (*s && str < end) *str++ = *s++;

    if (str < end) *str++ = '.';

    s = arkime_ip_byte_lookup[(ip >> 8) & 0xff];
    while (*s && str < end) *str++ = *s++;

    if (str < end) *str++ = '.';

    s = arkime_ip_byte_lookup[(ip >> 16) & 0xff];
    while (*s && str < end) *str++ = *s++;

    if (str < end) *str++ = '.';

    s = arkime_ip_byte_lookup[(ip >> 24) & 0xff];
    while (*s && str < end) *str++ = *s++;

    *str = '\0';
    return str;
}
/******************************************************************************/
LOCAL ArkimeCredentials_t *currentCredentials;
LOCAL GHashTable          *credentialProviders;

// Credentials from a service's own settings (s3AccessKeyId, sqsAccessKeyId) never rotate and are
// kept per service, so the s3 writer and an sqs reader with different keys don't share them.
// noServiceCredentials marks a service that was looked up and has none.
LOCAL GHashTable          *serviceCredentials;
LOCAL ArkimeCredentials_t  noServiceCredentials;
LOCAL ARKIME_LOCK_DEFINE(serviceCredentials);
/******************************************************************************/
LOCAL void arkime_credentials_free(ArkimeCredentials_t *creds)
{
    g_free(creds->id);
    g_free(creds->key);
    g_free(creds->token);
    ARKIME_TYPE_FREE(ArkimeCredentials_t, creds);
}
/******************************************************************************/
void arkime_credentials_register(const char *provider, ArkimeCredentialsGet func)
{
    if (!credentialProviders)
        credentialProviders = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, NULL);
    g_hash_table_insert(credentialProviders, g_strdup(provider), func);
}
/******************************************************************************/
void arkime_credentials_set(const char *id, const char *key, const char *token)
{
    ArkimeCredentials_t *creds = ARKIME_TYPE_ALLOC0(ArkimeCredentials_t);
    creds->id = g_strdup(id);
    creds->key = g_strdup(key);
    if (token)
        creds->token = g_strdup(token);

    arkime_free_later(currentCredentials, (GDestroyNotify)arkime_credentials_free);
    currentCredentials = creds;
}
/******************************************************************************/
ArkimeCredentials_t *arkime_credentials_get(const char *service, const char *idName, const char *keyName)
{
    if (idName && keyName) {
        ARKIME_LOCK(serviceCredentials);
        if (!serviceCredentials)
            serviceCredentials = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, NULL);

        ArkimeCredentials_t *creds = g_hash_table_lookup(serviceCredentials, service);
        if (!creds) {
            // An empty setting, eg from ARKIME_<node>__s3AccessKeyId=, is the same as unset
            char *id = arkime_config_str(NULL, idName, NULL);
            char *key = arkime_config_str(NULL, keyName, NULL);
            if (id && id[0] && key && key[0]) {
                creds = ARKIME_TYPE_ALLOC0(ArkimeCredentials_t);
                creds->id = g_strdup(id);
                creds->key = g_strdup(key);
                // The first service with settings also covers services without any, like before
                if (!currentCredentials)
                    arkime_credentials_set(id, key, NULL);
            } else {
                creds = &noServiceCredentials;
            }
            g_free(id);
            g_free(key);
            g_hash_table_insert(serviceCredentials, g_strdup(service), creds);
        }
        ARKIME_UNLOCK(serviceCredentials);

        if (creds != &noServiceCredentials)
            return creds;
    }

    if (currentCredentials)
        return currentCredentials;

    if (!config.provider) {
        config.provider = g_strdup("aws");
    }

    ArkimeCredentialsGet func = g_hash_table_lookup(credentialProviders, config.provider);
    if (!func) {
        LOGEXIT("ERROR - No credentials provider for %s", config.provider);
    }

    func(service);
    if (currentCredentials)
        return currentCredentials;

    LOGEXIT("ERROR - No credentials for %s", config.provider);
}
/******************************************************************************/
uint32_t arkime_add_named_func(const char *name, ArkimeNamedFunc func, void *cbuw)
{
    ARKIME_LOCK(namedFuncs);
    if (!namedFuncsHash)
        namedFuncsHash = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, NULL);

    ArkimeNamedInfo_t *info = g_hash_table_lookup(namedFuncsHash, name);
    if (!info) {
        if (namedFuncsMax + 1 >= MAX_NAMED_FUNCS) {
            LOGEXIT("ERROR - Too many named functions %s", name);
            return 0;
        }
        info = ARKIME_TYPE_ALLOC0(ArkimeNamedInfo_t);
        info->funcs = g_ptr_array_new();
        info->id = namedFuncsMax + 1; // Don't use 0
        namedFuncsArr[info->id] = info;
        g_hash_table_insert(namedFuncsHash, g_strdup(name), info);
        // publish only after the arr slot is filled, callers read without the lock
        ARKIME_THREAD_ATOMIC_STORE(namedFuncsMax, info->id);
    }

    uint32_t id = info->id;
    if (func) {
        ArkimeNamedFunc_t *funcInfo = ARKIME_TYPE_ALLOC0(ArkimeNamedFunc_t);
        funcInfo->cb = func;
        funcInfo->cbuw = cbuw;
        g_ptr_array_add(info->funcs, funcInfo);
        ARKIME_THREAD_ATOMIC_OR(arkime_has_named_func, 1ULL << id);
    }
    ARKIME_UNLOCK(namedFuncs);
    return id;
}
/******************************************************************************/
void arkime_call_named_func(uint32_t id, int thread, void *uw)
{
    if (id == 0 || id > ARKIME_THREAD_ATOMIC_LOAD(namedFuncsMax) || !ARKIME_HAS_NAMED_FUNC(id))
        return;
    ArkimeNamedInfo_t *info = namedFuncsArr[id];
    for (int i = 0; i < (int)info->funcs->len; i++) {
        ArkimeNamedFunc_t *funcInfo = g_ptr_array_index(info->funcs, i);
        funcInfo->cb(thread, uw, funcInfo->cbuw);
    }
}
/******************************************************************************/
// Parsers, plugins and detections load .so files and any script extension registered here,
// an extension registered with no loadFunc is loaded by its own code, like rules files
typedef struct {
    const char     *extension;
    ArkimeLoadFunc  loadFunc;
    int             loaded;   // already loaded from every directory
    int             so;
    int             dirLoader; // a detectionsDir loader's suffix, see arkime_detections_dir_register
} ArkimeLoadExtension_t;
LOCAL GPtrArray  *loadExtensions;
LOCAL GHashTable *loadSkipped;

typedef struct {
    char                  *filename;
    ArkimeLoadExtension_t *ext;
} ArkimeLoadFile_t;
/******************************************************************************/
LOCAL void arkime_load_extensions_init()
{
    if (loadExtensions)
        return;
    loadExtensions = g_ptr_array_new();
    ArkimeLoadExtension_t *ext = ARKIME_TYPE_ALLOC0(ArkimeLoadExtension_t);
    ext->extension = ".so";
    ext->so = 1;
    g_ptr_array_add(loadExtensions, ext);
}
/******************************************************************************/
LOCAL void arkime_register_load_ext(const char *extension, ArkimeLoadFunc loadFunc, int dirLoader)
{
    if (extension[0] != '.') {
        LOGEXIT("ERROR - Extension '%s' must start with a .", extension);
    }
    arkime_load_extensions_init();
    for (guint e = 0; e < loadExtensions->len; e++) {
        const ArkimeLoadExtension_t *other = g_ptr_array_index(loadExtensions, e);
        // detectionsDir loaders share suffixes through their claims, but a file one takes that
        // is also a script, a .so or a rules file would load twice, whichever registers first
        if (other->dirLoader != dirLoader && (g_str_has_suffix(other->extension, extension) || g_str_has_suffix(extension, other->extension))) {
            LOGEXIT("ERROR - The detectionsDir loader suffix '%s' overlaps '%s', which capture already loads another way",
                    dirLoader ? extension : other->extension, dirLoader ? other->extension : extension);
        }
        if (strcmp(other->extension, extension) == 0)
            return;
    }
    ArkimeLoadExtension_t *ext = ARKIME_TYPE_ALLOC0(ArkimeLoadExtension_t);
    ext->extension = extension;
    ext->loadFunc = loadFunc;
    ext->dirLoader = dirLoader;
    g_ptr_array_add(loadExtensions, ext);
}
/******************************************************************************/
void arkime_register_load_extension(const char *extension, ArkimeLoadFunc loadFunc)
{
    arkime_register_load_ext(extension, loadFunc, 0);
}
/******************************************************************************/
// A detectionsDir loader's suffix, the script loader leaves its files alone
void arkime_register_load_extension_dir(const char *extension)
{
    arkime_register_load_ext(extension, NULL, 1);
}
/******************************************************************************/
LOCAL ArkimeLoadExtension_t *arkime_load_find_extension(const char *filename)
{
    arkime_load_extensions_init();
    for (guint e = 0; e < loadExtensions->len; e++) {
        ArkimeLoadExtension_t *ext = g_ptr_array_index(loadExtensions, e);
        if (g_str_has_suffix(filename, ext->extension))
            return ext;
    }
    return NULL;
}
/******************************************************************************/
LOCAL int arkime_load_ext_file(const ArkimeLoadExtension_t *ext, const char *path, const char *soInit)
{
    if (ext->loadFunc)
        return ext->loadFunc(path);

    if (!ext->so) {
        LOG("ERROR - %s files aren't loaded this way: %s", ext->extension, path);
        return 1;
    }

    GModule *module = g_module_open(path, 0); /*G_MODULE_BIND_LAZY | G_MODULE_BIND_LOCAL);*/
    if (!module) {
        LOG("ERROR - Couldn't load '%s'\n%s", path, g_module_error());
        return 1;
    }

    void (*init)();
    if (!g_module_symbol(module, soInit, (gpointer *)(char *)&init) || init == NULL) {
        LOG("ERROR - Module %s doesn't have an %s", path, soInit);
        g_module_close(module);
        return 1;
    }

    init();
    return 0;
}
/******************************************************************************/
// Detections defined while a file loads remember it, so tuning can match on it
LOCAL int arkime_load_ext(const ArkimeLoadExtension_t *ext, const char *path, const char *soInit)
{
    arkime_detection_loading_file(path);
    const int ret = arkime_load_ext_file(ext, path, soInit);
    arkime_detection_loading_file(NULL);
    return ret;
}
/******************************************************************************/
int arkime_load_file(const char *path, const char *soInit)
{
    const ArkimeLoadExtension_t *ext = arkime_load_find_extension(path);
    if (!ext) {
        LOG("WARNING - '%s' has unknown extension", path);
        return 1;
    }
    return arkime_load_ext(ext, path, soInit);
}
/******************************************************************************/
LOCAL gint arkime_load_file_cmp(gconstpointer a, gconstpointer b)
{
    return strcmp(((ArkimeLoadFile_t *)a)->filename, ((ArkimeLoadFile_t *)b)->filename);
}
/******************************************************************************/
LOCAL gboolean arkime_load_skipped_warn(gpointer UNUSED(uw))
{
    GHashTableIter iter;
    gpointer       path;
    g_hash_table_iter_init(&iter, loadSkipped);
    while (g_hash_table_iter_next(&iter, NULL, &path)) {
        // Registered since it was skipped, by a plugin or by code that loads its own files
        if (arkime_load_find_extension(path))
            continue;
        LOG("WARNING - Not loading %s, nothing loads %s files, is the plugin that does in plugins?", (char *)path, strrchr(path, '.'));
    }
    return G_SOURCE_REMOVE;
}
/******************************************************************************/
// Load every file in dirs with a registered extension not yet loaded, except those
// the disableKey setting names. An optional dir may be missing, and once startup is
// done a file in it with no registered extension is warned about.
int arkime_load_dirs(char **dirs, const char *disableKey, const char *soInit, gboolean optional)
{
    arkime_load_extensions_init();
    if (optional && !loadSkipped) {
        loadSkipped = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, g_free);
        g_idle_add(arkime_load_skipped_warn, NULL);
    }

    ArkimeStringHashStd_t loaded;
    HASH_INIT(s_, loaded, arkime_string_hash, arkime_string_cmp);

    ArkimeString_t *hstring;
    int count = 0;

    char **disabled = arkime_config_str_list(NULL, disableKey, "");
    for (int d = 0; disabled[d]; d++) {
        hstring = ARKIME_TYPE_ALLOC0(ArkimeString_t);
        hstring->str = disabled[d];
        hstring->len = strlen(disabled[d]);
        HASH_ADD(s_, loaded, hstring->str, hstring);
    }

    for (int d = 0; dirs && dirs[d]; d++) {
        GError *error = 0;
        GDir   *dir = g_dir_open(dirs[d], 0, &error);

        if (error) {
            if (!optional || !g_error_matches(error, G_FILE_ERROR, G_FILE_ERROR_NOENT))
                LOG("Error with %s: %s", dirs[d], arkime_gerror_message(error));
            g_error_free(error);
            if (dir)
                g_dir_close(dir);
            continue;
        }

        if (!dir)
            continue;

        const gchar *filename;
        GArray      *files = g_array_new(FALSE, FALSE, sizeof(ArkimeLoadFile_t));

        while ((filename = g_dir_read_name(dir))) {
            // Skip hidden files/directories
            if (filename[0] == '.')
                continue;

            HASH_FIND(s_, loaded, filename, hstring);
            if (hstring) {
                if (config.debug) {
                    LOG("Skipping %s in %s since already loaded or disabled", filename, dirs[d]);
                }
                continue;
            }

            ArkimeLoadExtension_t *ext = arkime_load_find_extension(filename);
            if (!ext) {
                if (optional && strchr(filename, '.'))
                    g_hash_table_insert(loadSkipped, g_strdup(filename), g_build_filename(dirs[d], filename, NULL));
                continue;
            }
            if (ext->loaded || (!ext->loadFunc && !ext->so))
                continue;

            ArkimeLoadFile_t file = {g_strdup(filename), ext};
            g_array_append_val(files, file);
        }

        g_array_sort(files, arkime_load_file_cmp);

        for (guint i = 0; i < files->len; i++) {
            ArkimeLoadFile_t *file = &g_array_index(files, ArkimeLoadFile_t, i);
            gchar *path = g_build_filename(dirs[d], file->filename, NULL);

            if (arkime_load_ext(file->ext, path, soInit) != 0) {
                g_free(file->filename);
                g_free(path);
                continue;
            }

            hstring = ARKIME_TYPE_ALLOC0(ArkimeString_t);
            hstring->str = file->filename;
            hstring->len = strlen(file->filename);
            HASH_ADD(s_, loaded, hstring->str, hstring);
            count++;

            if (config.debug)
                LOG("Loaded %s", path);

            g_free(path);
        }
        g_array_free(files, TRUE);
        g_dir_close(dir);
    }

    HASH_FORALL_POP_HEAD2(s_, loaded, hstring) {
        g_free(hstring->str);
        ARKIME_TYPE_FREE(ArkimeString_t, hstring);
    }
    g_free(disabled); // NOT g_strfreev, because using the pointers

    return count;
}
/******************************************************************************/
// Later arkime_load_dirs calls only load extensions registered after this
void arkime_load_dirs_done()
{
    arkime_load_extensions_init();
    for (guint e = 0; e < loadExtensions->len; e++) {
        ((ArkimeLoadExtension_t *)g_ptr_array_index(loadExtensions, e))->loaded = 1;
    }
}
/******************************************************************************/

/*
void arkime_sched_init()
{
#ifdef _POSIX_PRIORITY_SCHEDULING
    struct sched_param sp;
    sp.sched_priority = sched_get_priority_max(SCHED_FIFO);
    int result = sched_setscheduler(0, SCHED_FIFO, &sp);
    if (result != 0) {
        LOG("WARNING: Failed to change to FIFO scheduler - %s", strerror(errno));
    } else if (config.debug) {
        LOG("Changed to FIFO scheduler with priority %d", sp.sched_priority);
    }
#endif
}
*/
/******************************************************************************/
LOCAL void arkime_mlockall_init()
{
#ifdef _POSIX_MEMLOCK
    struct rlimit l;
    getrlimit(RLIMIT_MEMLOCK, &l);
    if (l.rlim_max != RLIM_INFINITY && l.rlim_max < 4000000000LL) {
        LOG("WARNING - memlock in limits.conf must be unlimited or at least 4000000, currently %lu", (unsigned long)l.rlim_max / 1024);
        return;
    }

    if (l.rlim_cur != l.rlim_max) {
        if (config.debug)
            LOG("Setting memlock soft to %lu", (unsigned long)l.rlim_max);
        l.rlim_cur = l.rlim_max;
        setrlimit(RLIMIT_MEMLOCK, &l);
    }

    int result = mlockall(MCL_FUTURE | MCL_CURRENT);
    if (result != 0) {
        LOG("WARNING - Failed to mlockall - %s", strerror(errno));
    } else if (config.debug) {
        LOG("mlockall with max of %lu", (unsigned long)l.rlim_max);
    }
#endif
}

/******************************************************************************/
gboolean arkime_is_main_thread()
{
    return pthread_self() == mainThread;
}

/******************************************************************************/
#ifdef SFUZZLOCH

/* This replaces main for libFuzzer.  Basically initializes everything like main
 * would for starting up and sets some important settings.  Must be run from tests
 * directory, and config.test.ini will be loaded for fuzz node.
 */

int
LLVMFuzzerInitialize(int *UNUSED(argc), char ***UNUSED(argv))
{
    config.configFile = g_strdup("config.test.ini");
    config.dryRun = 1;
    config.pcapReadOffline = 1;
    config.hostName = strdup("fuzz.example.com");
    config.nodeName = strdup("fuzz");
    config.ignoreErrors = 1;

    memset(hashKey, 0, sizeof(hashKey));
    arkime_packet_set_interface(0, 0, DLT_EN10MB, config.snapLen);

    arkime_free_later_init();
    arkime_hex_init();
    arkime_http_init();
    arkime_config_init();
    arkime_nets_init();
    arkime_cloud_init();
    arkime_writers_init();
    arkime_writers_start("null");
    arkime_readers_init();
    arkime_readers_set("scheme");
    arkime_plugins_init();
    arkime_field_init();
    arkime_db_init();
    arkime_detections_init();
    arkime_python_init();
    arkime_mprotocol_init();
    arkime_packet_init();
    arkime_config_load_packet_ips();
    arkime_yara_init();
    arkime_parsers_init();
    arkime_session_init();
    arkime_dedup_init();
    arkime_plugins_load(config.plugins, TRUE);
    arkime_config_load_override_ips();
    arkime_mprotocol_config();
    arkime_session_config();
    arkime_rules_init();
    arkime_detections_dir_start();
    arkime_reader_scheme_register("fuzz", NULL, NULL);
    return 0;
}

/******************************************************************************/
/* In libFuzzer mode this is called for each packet.
 * There are no packet threads in fuzz mode, and the batch call will actually
 * process the packet.  The current time just increases for each packet.
 */
int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
    arkime_reader_scheme_process("fuzz://foo", (uint8_t *)data, size, NULL, NULL);
    return 0;
}
/******************************************************************************/
#elif FUZZLOCH

/* This replaces main for libFuzzer.  Basically initializes everything like main
 * would for starting up and sets some important settings.  Must be run from tests
 * directory, and config.test.ini will be loaded for fuzz node.
 */

ArkimePacketBatch_t   batch;
uint64_t              fuzzloch_sessionid = 0;

int
LLVMFuzzerInitialize(int *UNUSED(argc), char ***UNUSED(argv))
{
    config.configFile = g_strdup("config.test.ini");
    config.dryRun = 1;
    config.pcapReadOffline = 1;
    config.hostName = strdup("fuzz.example.com");
    config.nodeName = strdup("fuzz");
    config.ignoreErrors = 1;

    memset(hashKey, 0, sizeof(hashKey));
    arkime_packet_set_interface(0, 0, DLT_EN10MB, config.snapLen);

    arkime_free_later_init();
    arkime_hex_init();
    arkime_http_init();
    arkime_config_init();
    arkime_nets_init();
    arkime_cloud_init();
    arkime_writers_init();
    arkime_writers_start("null");
    arkime_readers_init();
    arkime_readers_set("null");
    arkime_plugins_init();
    arkime_field_init();
    arkime_db_init();
    arkime_detections_init();
    arkime_python_init();
    arkime_mprotocol_init();
    arkime_packet_init();
    arkime_config_load_packet_ips();
    arkime_yara_init();
    arkime_parsers_init();
    arkime_session_init();
    arkime_dedup_init();
    arkime_plugins_load(config.plugins, TRUE);
    arkime_config_load_override_ips();
    arkime_mprotocol_config();
    arkime_session_config();
    arkime_rules_init();
    arkime_detections_dir_start();
    arkime_packet_batch_init(&batch);
    return 0;
}

/******************************************************************************/
/* In libFuzzer mode this is called for each packet.
 * There are no packet threads in fuzz mode, and the batch call will actually
 * process the packet.  The current time just increases for each packet.
 */
int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
    static uint64_t       ts = 10000;
    BSB                   bsb;

    BSB_INIT(bsb, data, size);

    fuzzloch_sessionid++;

    while (BSB_REMAINING(bsb) > 3 && !BSB_IS_ERROR(bsb)) {
        uint16_t len = 0;
        BSB_IMPORT_u16(bsb, len);

        if (len == 0 || len > BSB_REMAINING(bsb))
            break;

        u_char *ptr = 0;
        BSB_IMPORT_ptr(bsb, ptr, len);

        if (!ptr || BSB_IS_ERROR(bsb))
            break;

        // LOG("Packet %llu %d", fuzzloch_sessionid, len);

        ArkimePacket_t *packet = arkime_packet_alloc();
        packet->pktlen         = len;
        packet->pkt            = ptr;
        packet->ts.tv_sec      = ts >> 4;
        packet->ts.tv_usec     = ts & 0xf;
        ts++;
        packet->readerFilePos  = 0;
        packet->readerPos      = 0;

        // In FUZZ mode batch will actually process it
        arkime_packet_batch(&batch, packet);
    }

    return 0;
}
#else
int main(int argc, char **argv)
{
    signal(SIGHUP, reload);
    signal(SIGINT, controlc);
    signal(SIGTERM, terminate);
    signal(SIGUSR1, exit);
    signal(SIGCHLD, SIG_IGN);

    mainThread = pthread_self();

    mainLoop = g_main_loop_new(NULL, FALSE);

    // Random so traffic can't be crafted to collide in the session table, keyed string hashes or dedup
    if (RAND_bytes((unsigned char *)hashKey, sizeof(hashKey)) != 1)
        LOGEXIT("ERROR - Couldn't generate random hash key");

    parse_args(argc, argv);
    if (config.debug)
        LOG("THREAD %p", (gpointer)pthread_self());

    if (config.insecure)
        LOG("\n\nDON'T DO IT!!!! `--insecure` is a bad idea\n\n");

    arkime_free_later_init();
    arkime_hex_init();
    arkime_http_init();
    arkime_command_init();
    arkime_config_init();
    arkime_nets_init();
    arkime_command_register("version", arkime_cmd_version, "Arkime Version");
    arkime_command_register("shutdown", arkime_cmd_shutdown, "Shutdown Arkime");
    arkime_command_register_opts("perf-stats", arkime_cmd_perf_stats, "Internal queue, hash and table stats for performance debugging",
                                 "--all", "Also list empty session protocols and scan hash buckets and dedup slots (slower)",
                                 "--human", "Print timestamps as local date/time instead of epoch seconds",
                                 NULL);
    arkime_cloud_init();
    arkime_writers_init();
    arkime_readers_init();
    arkime_plugins_init();
    arkime_plugins_load(config.rootPlugins, FALSE);
    if (config.pcapReadOffline) {
        if (useScheme ||
            (config.pcapReadFiles && config.pcapReadFiles[0] && strstr(config.pcapReadFiles[0], "://")) ||
            (config.pcapReadDirs && config.pcapReadDirs[0] && strstr(config.pcapReadDirs[0], "://")))
            arkime_readers_set("scheme");
        else
            arkime_readers_set("libpcap-file");
    } else {
        arkime_readers_set(NULL);
    }
    if (!config.pcapReadOffline) {
        arkime_drop_privileges();
        config.copyPcap = 1;
        arkime_mlockall_init();
    }
    arkime_field_init();
    arkime_db_init();
    arkime_detections_init();
    arkime_python_init();
    arkime_mprotocol_init();
    arkime_packet_init();
    arkime_config_load_packet_ips();
    arkime_yara_init();
    arkime_parsers_init();
    arkime_session_init();
    arkime_dedup_init();
    arkime_plugins_load(config.plugins, TRUE);
    arkime_event_check();
    arkime_config_load_override_ips();
    arkime_mprotocol_config();
    arkime_session_config();
    arkime_rules_init();
    arkime_detections_dir_start();
    g_timeout_add(1, arkime_ready_gfunc, 0);

    g_main_loop_run(mainLoop);

    if (!config.pcapReadOffline || config.debug)
        LOG("Final cleanup");
    arkime_plugins_exit();
    arkime_parsers_exit();
    arkime_detections_exit();
    arkime_event_exit();
    arkime_nets_exit();
    arkime_db_exit();
    arkime_http_exit();
    arkime_field_exit();
    arkime_readers_exit();
    arkime_dedup_exit();
    arkime_config_exit();
    arkime_rules_exit();
    arkime_yara_exit();

    g_main_loop_unref(mainLoop);

    free_args();
    exit(0);
}
#endif
