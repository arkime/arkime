/******************************************************************************/
/* arkime.h -- General Arkime include file
 *
 * Copyright 2012-2017 AOL Inc. All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <ctype.h>
#include <unistd.h>
#define __FAVOR_BSD
#include <netinet/in.h>
#include <netinet/ip.h>
#include <netinet/ip6.h>
#include <netinet/tcp.h>
#include <netinet/udp.h>
#include <sys/time.h>
#include "http_parser.h"
#include "dll.h"
#include "hash.h"
#include "bsb.h"

#define GLIB_DISABLE_DEPRECATION_WARNINGS
#include "glib.h"

#define UNUSED(x) x __attribute((unused))

#if defined(__clang__)
#define SUPPRESS_SIGNED_INTEGER_OVERFLOW __attribute__((no_sanitize("integer")))
#define SUPPRESS_UNSIGNED_INTEGER_OVERFLOW __attribute__((no_sanitize("integer")))
#define SUPPRESS_SHIFT __attribute__((no_sanitize("shift")))
#define SUPPRESS_ALIGNMENT __attribute__((no_sanitize("alignment")))
#define SUPPRESS_INT_CONVERSION __attribute__((no_sanitize("implicit-integer-sign-change")))
#elif __GNUC__ >= 5
#define SUPPRESS_SIGNED_INTEGER_OVERFLOW
#define SUPPRESS_UNSIGNED_INTEGER_OVERFLOW
#define SUPPRESS_SHIFT __attribute__((no_sanitize_undefined()))
#define SUPPRESS_ALIGNMENT __attribute__((no_sanitize_undefined()))
#define SUPPRESS_INT_CONVERSION
#else
#define SUPPRESS_SIGNED_INTEGER_OVERFLOW
#define SUPPRESS_UNSIGNED_INTEGER_OVERFLOW
#define SUPPRESS_SHIFT
#define SUPPRESS_ALIGNMENT
#define SUPPRESS_INT_CONVERSION
#endif

#if defined(__APPLE__)
#define ARKIME_CACHE_LINE_SIZE 128
#else
#define ARKIME_CACHE_LINE_SIZE 64
#endif
#define ARKIME_CACHE_ALIGN __attribute__((aligned(ARKIME_CACHE_LINE_SIZE)))

#define ARKIME_API_VERSION 706

#define ARKIME_SESSIONID_LEN  40
#define ARKIME_SESSIONID6_LEN 40
#define ARKIME_SESSIONID4_LEN 16

#define ARKIME_V6_TO_V4(_addr) (((uint32_t *)(_addr).s6_addr)[3])

// Limited by ArkimePacket_t.pktlen being a uint16_t
#define ARKIME_PACKET_MAX_LEN 0xffff

#define ARKIME_ETHERTYPE_ETHER   0
// If an ethertype is unknown this ethertype will be called
#define ARKIME_ETHERTYPE_UNKNOWN 1
// The first 2 bytes have the ethertype
#define ARKIME_ETHERTYPE_DETECT  2
// Corrupt packet
#define ARKIME_ETHERTYPE_CORRUPT 3
// LLC XID frame
#define ARKIME_ETHERTYPE_XID     4
#define ARKIME_ETHERTYPE_TEB     0x6558
#define ARKIME_ETHERTYPE_RAWFR   0x6559
#define ARKIME_ETHERTYPE_NSH     0x894F
#define ARKIME_ETHERTYPE_MPLS    0x8847
#define ARKIME_ETHERTYPE_QINQ    0x88a8

#define ARKIME_IPPROTO_UNKNOWN 255
#define ARKIME_IPPROTO_MAX     256
#define ARKIME_SESSION_IS_v6(s) ((s)->v6 == 1)
#define ARKIME_SESSION_IS_v4(s) ((s)->v6 == 0)

#define ARKIME_VAR_ARG_STR_SKIP GINT_TO_POINTER(1)
#define ARKIME_VAR_ARG_INT_SKIP (char *)0x7fffffffffffffffLL

#define POINTER_TO_FLOAT(p) *(float *)&p

/******************************************************************************/
/*
 * Base Hash Table Types
 */
typedef struct arkime_int {
    struct arkime_int    *i_next, *i_prev;
    uint32_t              i_hash;
    short                 i_bucket;
} ArkimeInt_t;

typedef struct {
    struct arkime_int *i_next, *i_prev;
    int                i_count;
} ArkimeIntHead_t;

typedef HASH_VAR(s_, ArkimeIntHash_t, ArkimeIntHead_t, 1);
typedef HASH_VAR(s_, ArkimeIntHashStd_t, ArkimeIntHead_t, 13);

typedef struct arkime_string {
    struct arkime_string *s_next, *s_prev;
    char                 *str;
    uint32_t              s_hash;
    gpointer              uw;
    uint16_t              s_bucket;
    uint16_t              len: 15;
    uint16_t              utf8: 1;
} ArkimeString_t;

typedef struct {
    struct arkime_string *s_next, *s_prev;
    int                   s_count;
} ArkimeStringHead_t;
typedef HASH_VAR(s_, ArkimeStringHash_t, ArkimeStringHead_t, 1);
typedef HASH_VAR(s_, ArkimeStringHashStd_t, ArkimeStringHead_t, 13);

/******************************************************************************/
/*
 * Generic object field type
 */

typedef struct arkime_field_object {
    struct arkime_field_object      *o_next, *o_prev;
    uint32_t                         o_hash;
    short                            o_bucket;
    void                            *object;
} ArkimeFieldObject_t;

typedef struct {
    struct arkime_field_object      *o_next, *o_prev;
    short                            o_count;
} ArkimeFieldObjectHead_t;

typedef HASH_VAR(o_, ArkimeFieldObjectHash_t, ArkimeFieldObjectHead_t, 1);
typedef HASH_VAR(o_, ArkimeFieldObjectHashStd_t, ArkimeFieldObjectHead_t, 13);

struct arkime_session;

typedef void (* ArkimeFieldObjectSaveFunc)(BSB *jbsb, ArkimeFieldObject_t *object, struct arkime_session *session);
typedef void (* ArkimeFieldObjectFreeFunc)(ArkimeFieldObject_t *object);
typedef uint32_t (* ArkimeFieldObjectHashFunc)(const void *key);
typedef int (* ArkimeFieldObjectCmpFunc)(const void *keyv, const void *elementv);

typedef void (* ArkimeFieldSetFunc)(struct arkime_session *session, int pos, void *value);
typedef void *(* ArkimeFieldGetFunc)(const struct arkime_session *session, int pos);

/******************************************************************************/
/*
 * Information about the various fields that we capture
 */

typedef enum {
    ARKIME_FIELD_TYPE_INT,
    ARKIME_FIELD_TYPE_INT_ARRAY,
    ARKIME_FIELD_TYPE_INT_ARRAY_UNIQUE,
    ARKIME_FIELD_TYPE_INT_HASH,
    ARKIME_FIELD_TYPE_INT_GHASH,
    ARKIME_FIELD_TYPE_STR,
    ARKIME_FIELD_TYPE_STR_ARRAY,
    ARKIME_FIELD_TYPE_STR_HASH,
    ARKIME_FIELD_TYPE_STR_GHASH,
    ARKIME_FIELD_TYPE_IP,
    ARKIME_FIELD_TYPE_IP_GHASH,
    ARKIME_FIELD_TYPE_FLOAT,
    ARKIME_FIELD_TYPE_FLOAT_ARRAY,
    ARKIME_FIELD_TYPE_FLOAT_GHASH,
    ARKIME_FIELD_TYPE_OBJECT
} ArkimeFieldType;

#define ARKIME_FIELD_TYPE_IS_INT(t) (t >= ARKIME_FIELD_TYPE_INT && t <= ARKIME_FIELD_TYPE_INT_GHASH)
#define ARKIME_FIELD_TYPE_IS_STR(t) (t >= ARKIME_FIELD_TYPE_STR && t <= ARKIME_FIELD_TYPE_STR_GHASH)
#define ARKIME_FIELD_TYPE_IS_IP(t)  (t >= ARKIME_FIELD_TYPE_IP && t <= ARKIME_FIELD_TYPE_IP_GHASH)
#define ARKIME_FIELD_TYPE_IS_FLOAT(t)  (t >= ARKIME_FIELD_TYPE_FLOAT && t <= ARKIME_FIELD_TYPE_FLOAT_GHASH)

/* These are ones you should set */
/* Field should be set on all linked sessions */
#define ARKIME_FIELD_FLAG_LINKED_SESSIONS    0x0001
/* Force the field to be utf8 */
#define ARKIME_FIELD_FLAG_FORCE_UTF8         0x0004
/* Don't create in fields db table */
#define ARKIME_FIELD_FLAG_NODB               0x0008
/* Not a real field in capture, just in viewer */
#define ARKIME_FIELD_FLAG_FAKE               0x0010
/* Don't save this field's data into memory or ES */
#define ARKIME_FIELD_FLAG_DISABLED           0x0020
/* Save in memory but not in db.c loop, saved another way */
#define ARKIME_FIELD_FLAG_NOSAVE             0x0040
/* Added Cnt */
#define ARKIME_FIELD_FLAG_CNT                0x1000
/* Added -cnt */
#define ARKIME_FIELD_FLAG_ECS_CNT            0x2000
/* prepend ip stuff - don't use */
#define ARKIME_FIELD_FLAG_IPPRE              0x4000
/* new value has to be different from last value */
#define ARKIME_FIELD_FLAG_DIFF_FROM_LAST     0x8000

#define ARKIME_FIELD_STRKIND_NORMAL   0
#define ARKIME_FIELD_STRKIND_UPPER    1
#define ARKIME_FIELD_STRKIND_LOWER    2

typedef struct arkime_field_info {
    struct arkime_field_info *d_next, *d_prev; /* Must be first */
    char                     *dbFieldFull;     /* Must be second - this is the full version example:mysql.user-term */
    char                     *dbField;         /* - this is the version used in db writing example:user-term */
    uint32_t                  d_hash;
    uint16_t                  d_bucket;
    uint16_t                  d_count;

    struct arkime_field_info *e_next, *e_prev;
    char                     *expression;
    uint32_t                  e_hash;
    uint16_t                  e_bucket;
    uint16_t                  e_count;

    int16_t                   dbFieldLen;
    int16_t                   dbGroupNum;
    char                     *dbGroup;
    int16_t                   dbGroupLen;
    char                     *group;
    char                     *kind;
    char                     *category;
    int16_t                   pos;
    ArkimeFieldType           type;
    uint16_t                  flags;
    char                      ruleEnabled;
    uint16_t                  cntForPos;
    char                     *transform;
    char                     *aliases;
    char                     *friendlyName;
    char                     *requiredRight;
    char                      strKind;

    ArkimeFieldSetFunc        setCb;
    ArkimeFieldGetFunc        getCb;

    ArkimeFieldObjectSaveFunc object_save;
    ArkimeFieldObjectFreeFunc object_free;
    ArkimeFieldObjectHashFunc object_hash;
    ArkimeFieldObjectCmpFunc  object_cmp;
    char                      runsFieldSet;    // internal field that calls ARKIME_RULES_RUN_FIELD_SET, see arkime_field_internal_sets_rules
} ArkimeFieldInfo_t;

typedef struct {
    union {
        char                       *str;
        GPtrArray                  *sarray;
        ArkimeStringHashStd_t      *shash;
        int                         i;
        GArray                     *iarray;
        ArkimeIntHashStd_t         *ihash;
        float                       f;
        GArray                     *farray;
        GHashTable                 *ghash;
        struct in6_addr            *ip;
        ArkimeFieldObjectHashStd_t *ohash;
    };
    uint32_t                        jsonSize;
} ArkimeField_t;

#define ARKIME_FIELD_OP_SET           0
#define ARKIME_FIELD_OP_SET_IF_LESS   1
#define ARKIME_FIELD_OP_SET_IF_MORE   2
#define ARKIME_FIELD_OP_SET_FROM_NOW  3 // _maxPacketsToSave: +N, N more than the session has now

typedef struct {
    char                 *str;
    union {
        int               strLenOrInt;
        float             f;
    };
    int16_t               fieldPos;
    int16_t               matchPos;
    int8_t                set;
} ArkimeFieldOp_t;

#define ARKIME_FIELD_OPS_FLAGS_COPY 0x0001
typedef struct {
    ArkimeFieldOp_t      *ops;
    uint16_t              size;
    uint16_t              num;
    uint16_t              flags;
} ArkimeFieldOps_t;

#define ARKIME_LOCK_DEFINE(var)         pthread_mutex_t var##_mutex = PTHREAD_MUTEX_INITIALIZER
#define ARKIME_LOCK_EXTERN(var)         pthread_mutex_t var##_mutex
#define ARKIME_LOCK_INIT(var)           pthread_mutex_init(&var##_mutex, NULL)
#define ARKIME_LOCK(var)                pthread_mutex_lock(&var##_mutex)
#define ARKIME_UNLOCK(var)              pthread_mutex_unlock(&var##_mutex)

#define ARKIME_COND_DEFINE(var)         pthread_cond_t var##_cond = PTHREAD_COND_INITIALIZER
#define ARKIME_COND_EXTERN(var)         pthread_cond_t var##_cond
#define ARKIME_COND_INIT(var)           pthread_cond_init(&var##_cond, NULL)
#define ARKIME_COND_WAIT(var)           pthread_cond_wait(&var##_cond, &var##_mutex)
#define ARKIME_COND_TIMEDWAIT(var, _ts) pthread_cond_timedwait(&var##_cond, &var##_mutex, &_ts)
#define ARKIME_COND_BROADCAST(var)      pthread_cond_broadcast(&var##_cond)
#define ARKIME_COND_SIGNAL(var)         pthread_cond_signal(&var##_cond)

#define ARKIME_THREAD_INCR(var)              __sync_add_and_fetch(&var, 1)
#define ARKIME_THREAD_INCRNEW(var)           __sync_add_and_fetch(&var, 1)
#define ARKIME_THREAD_INCROLD(var)           __sync_fetch_and_add(&var, 1)
#define ARKIME_THREAD_INCR_NUM(var, num)     __sync_add_and_fetch(&var, num)
#define ARKIME_THREAD_INCROLD_NUM(var, num)  __sync_fetch_and_add(&var, num)

#define ARKIME_THREAD_DECR(var)              __sync_sub_and_fetch(&var, 1)
#define ARKIME_THREAD_DECRNEW(var)           __sync_sub_and_fetch(&var, 1)
#define ARKIME_THREAD_DECROLD(var)           __sync_fetch_and_sub(&var, 1)
#define ARKIME_THREAD_DECR_NUM(var, num)     __sync_sub_and_fetch(&var, num)

#define ARKIME_THREAD_ATOMIC_STORE(var, val)         __atomic_store_n(&(var), (val), __ATOMIC_RELEASE)
#define ARKIME_THREAD_ATOMIC_LOAD(var)               __atomic_load_n(&(var), __ATOMIC_ACQUIRE)
#define ARKIME_THREAD_ATOMIC_OR(var, val)            __atomic_or_fetch(&(var), (val), __ATOMIC_RELEASE)
#define ARKIME_THREAD_ATOMIC_STORE_RELAXED(var, val) __atomic_store_n(&(var), (val), __ATOMIC_RELAXED)
#define ARKIME_THREAD_ATOMIC_LOAD_RELAXED(var)       __atomic_load_n(&(var), __ATOMIC_RELAXED)

/* You are probably looking here because you think 24 is too low, really it isn't.
 * Instead, use jemalloc and increase the number of threads used for reading packets.
 * https://arkime.com/faq#why-am-i-dropping-packets
 */
#define ARKIME_MAX_PACKET_THREADS 24

#define MAX_INTERFACES 32
#define MAX_THREADS_PER_INTERFACE 12

#ifndef LOCAL
#define LOCAL static
#endif

// snprintf that returns the actual length written, not the would-have-been length
#define arkime_snprintf_len(buf, bufsize, ...) \
    ({ int _r = snprintf(buf, bufsize, __VA_ARGS__); \
       _r >= (int)(bufsize) ? (int)(bufsize) - 1 : _r; })

#ifndef CLOCK_MONOTONIC_COARSE
#define CLOCK_MONOTONIC_COARSE CLOCK_MONOTONIC
#endif

#ifndef CLOCK_REALTIME_COARSE
#define CLOCK_REALTIME_COARSE CLOCK_REALTIME
#endif

/******************************************************************************/

/******************************************************************************/
/*
 * Configuration Information
 */
enum ArkimeRotate {
    ARKIME_ROTATE_HOURLY,
    ARKIME_ROTATE_HOURLY2,
    ARKIME_ROTATE_HOURLY3,
    ARKIME_ROTATE_HOURLY4,
    ARKIME_ROTATE_HOURLY6,
    ARKIME_ROTATE_HOURLY8,
    ARKIME_ROTATE_HOURLY12,
    ARKIME_ROTATE_DAILY,
    ARKIME_ROTATE_WEEKLY,
    ARKIME_ROTATE_MONTHLY
};

/* Field numbers are signed
 * [ARKIME_FIELD_SPECIAL_MIN, -1)                   - Rules only, Op fields
 * -1                                               - Field not found for lookups
 * [0, config.maxDbField)                           - Normal fields
 * [config.maxDbField, config.minInternalField)     - Unused fields
 * [config.minInternalField, ARKIME_FIELDS_MAX)     - Internal fields
 */

#define ARKIME_FIELD_NOT_FOUND  -1
#define ARKIME_FIELDS_MAX 1536
// A field with more json than this causes a mid save
#define ARKIME_FIELD_MAX_JSON_SIZE 20000

typedef struct arkime_config {
    gboolean  quitting;
    char     *configFile;
    char     *nodeName;
    char     *hostName;
    char    **pcapReadFiles;
    char    **pcapReadDirs;
    char    **pcapFileLists;
    gboolean  pcapReadOffline;
    gchar   **extraTags;
    gchar   **extraOps;
    ArkimeFieldOps_t ops;
    gchar     debug;
    gboolean  insecure;
    gboolean  dumpConfig;
    gboolean  regressionTests;
    gboolean  quiet;
    gboolean  dryRun;
    gboolean  testsDb;          // --tests, a dry run that prints the sessions
    gboolean  noSPI;
    gboolean  copyPcap;
    gboolean  pcapRecursive;
    gboolean  noStats;
    gboolean  pcapMonitor;
    gboolean  pcapDelete;
    gboolean  pcapSkip;
    gboolean  pcapReprocess;
    gboolean  flushBetween;
    gboolean  noLoadTags;
    gboolean  trackESP;
    gboolean  noLockPcap;
    gint      pktsToRead;

    GHashTable *override;

    uint64_t  ipSavePcap[4];
    uint64_t  etherSavePcap[1024];

    enum ArkimeRotate rotate;

    int       writeMethod;

    HASH_VAR(s_, dontSaveTags, ArkimeStringHead_t, 11);
    ArkimeFieldInfo_t *fields[ARKIME_FIELDS_MAX];
    int                maxDbField;
    int                minInternalField;
    int                tagsStringField;

    int                numPlugins;

    GRegex  *offlineRegex;
    char     *prefix;        // sessions indices, sessionsDbPrefix, then prefix with a sessionsDbUrl or the cluster one
    char     *clusterPrefix; // stats, dstats, files, fields and sequence, dbPrefix or prefix
    char     *nodeClass;
    char     *elasticsearch;
    char    **interface;
    int       interfaceCnt;
    int       pcapDirPos;
    char    **pcapDir;
    char     *pcapDirTemplate;
    char     *bpf;
    char     *yara;
    char     *caTrustFile;
    char    **geoASNFile;
    char    **geoFile;
    char     *rirFile;
    char     *ouiFile;
    char     *dropUser;
    char     *dropGroup;
    char    **pluginsDir;
    char    **parsersDir;

    char    **rootPlugins;
    char    **plugins;
    char    **smtpIpHeaders;

    double    maxFileSizeG;
    uint64_t  maxFileSizeB;
    uint32_t  maxFileTimeM;
    uint32_t  maxPacketsInQueue;
    uint32_t  dbBulkSize;
    uint32_t  dbFlushTimeout;
    uint32_t  maxESConns;
    uint32_t  maxESRequests;
    uint32_t  logEveryXPackets;
    uint32_t  pcapBufferSize;
    uint32_t  pcapWriteSize;
    uint32_t  maxWriteBuffers;
    uint32_t  fragsTimeout;
    uint32_t  maxFrags;
    uint32_t  snapLen;
    uint32_t  maxMemPercentage;
    uint32_t  maxReqBody;
    int       packetThreads;

    char      logUnknownProtocols;
    char      logESRequests;
    char      logFileCreation;
    char      logHTTPConnections;
    char      parseSMTPHeaderAll;
    char      ja3Strings;
    char      parseQSValue;
    char      parseCookieValue;
    char      parseHTTPHeaderRequestAll;
    char      parseHTTPHeaderResponseAll;
    char      supportSha256;
    char      reqBodyOnlyUtf8;
    char      compressES;
    char      readTruncatedPackets;
    char      yaraEveryPacket;
    char     *pcapDirAlgorithm;
    char      corruptSavePcap;
    char      autoGenerateId;
    char      ignoreErrors;
    char      enablePacketLen;
    char      gapPacketPos;
    char      enablePacketDedup;
    char      sessionIdMode;
    char     *provider;
    char     *profile;
    char     *commandSocket;
    char      commandWait;
    char      noRefresh;
    char    **commandList;
    char    **detectionsDir;
    char      noConfigOption;
    gboolean  pcapSorted;
    gboolean  pcapFollowLinks;
} ArkimeConfig_t;

typedef struct {
    ArkimeFieldOps_t  *ops;
    char              *tagsStr[10];
    char              *country;
    char              *region;
    char              *city;
    char              *asn;
    char              *rir;
    uint32_t           asNum;
    uint8_t            countryLen;
    uint8_t            regionLen;
    uint8_t            cityLen;
    uint8_t            asnLen;
    char               numtags;
} ArkimeIpInfo_t;

/******************************************************************************/
/*
 * Parser
 */

#define ARKIME_WHICH_IS_CLIENT(_w) ((_w) == 0)
#define ARKIME_WHICH_IS_SERVER(_w) ((_w) == 1)

#define ARKIME_PARSER_UNREGISTER -1
// Deprecated: byte-based UDP classifiers are automatically skipped on UDP/53 in arkime_parsers_classify_udp.
#define ARKIME_RETURN_IF_DNS_PORT if (session->port1 == 53 || session->port2 == 53) return
typedef int (* ArkimeParserFunc)(struct arkime_session *session, void *uw, const uint8_t *data, int remaining, int which);
typedef void (* ArkimeParserFreeFunc)(struct arkime_session *session, void *uw);
typedef void (* ArkimeParserSaveFunc)(struct arkime_session *session, void *uw, int final);

typedef struct {
    ArkimeParserFunc      parserFunc;
    void                 *uw;
    ArkimeParserFreeFunc  parserFreeFunc;
    ArkimeParserSaveFunc  parserSaveFunc;

} ArkimeParserInfo_t;

typedef struct {
    uint8_t *mem[2];      // the allocation, buf points inside it
    uint8_t *buf[2];      // the buffer to parse, points inside mem
    int      memSize[2];  // size of mem
    int      len[2];      // length of buf
    int      state[2];
    int      skipping[2];
    uint16_t bufMax;
    int      serverWhich;
    uint8_t  version;
    uint8_t  flags;
} ArkimeParserBuf_t;

// Parsers may set this in flags once a message decodes, the stream is then known to be
// the protocol and a bad message is skipped by its length instead of unregistering
#define ARKIME_PARSER_BUF_FLAG_DECODED 0x80

/******************************************************************************/
struct arkime_pcap_timeval {
    uint32_t tv_sec;               /* seconds */
    uint32_t tv_usec;              /* microseconds */
};
struct arkime_pcap_sf_pkthdr {
    struct arkime_pcap_timeval ts; /* time stamp */
    uint32_t caplen;               /* length of portion present */
    uint32_t pktlen;               /* length this packet (off wire) */
};

/******************************************************************************/
#define ARKIME_PACKET_TUNNEL_GRE        0x01
#define ARKIME_PACKET_TUNNEL_PPPOE      0x02
#define ARKIME_PACKET_TUNNEL_MPLS       0x04
#define ARKIME_PACKET_TUNNEL_PPP        0x08
#define ARKIME_PACKET_TUNNEL_GTP        0x10
#define ARKIME_PACKET_TUNNEL_VXLAN      0x20
#define ARKIME_PACKET_TUNNEL_VXLAN_GPE  0x40
#define ARKIME_PACKET_TUNNEL_GENEVE     0x80
#define ARKIME_PACKET_TUNNEL_AH         0x100
#define ARKIME_PACKET_TUNNEL_ERSPAN     0x200
#define ARKIME_PACKET_TUNNEL_L2TP       0x400
// The tunnel field below is 16 bits, the last flag is 0x8000

#define ARKIME_PACKET_LEN_FILE_DONE     1

typedef struct arkimepacket_t ArkimePacket_t;
struct arkimepacket_t {
    ArkimePacket_t *packet_next, *packet_prev;
    struct timeval  ts;                   // timestamp
    uint8_t        *pkt;                  // full packet
    uint64_t        writerFilePos;        // where in output file
    union {
        uint64_t        readerFilePos;    // where in input file
        ArkimePacket_t *fragPackets;      // ONLY if wasfrag, the packets from the wire
    };
    uint32_t        writerFileNum;        // file number in db
    uint32_t        hash;                 // Saved hash
    uint16_t        pktlen;               // length of packet
    uint16_t        payloadLen;           // length of ip payload
    uint16_t        payloadOffset;        // offset to ip payload from start
    uint16_t        vlan;                 // non zero if the reader gets the vlan
    uint16_t        tunnel;               // tunnel type
    uint8_t         ipProtocol;           // ip protocol
    uint8_t         mProtocol;            // arkime protocol
    uint8_t         readerPos;            // offline - fileInfo, online - which interface
    uint8_t         interfaceIndex;       // which interface within fileInfo[readerPos] (pcapng EPB interface_id)
    uint32_t        etherOffset: 11;      // offset to current ethernet frame from start
    uint32_t        outerEtherOffset: 11; // offset to previous ethernet frame from start
    uint32_t        fragDepth: 4;         // ONLY if wasfrag, the deepest ip layer that was reassembled
    uint32_t        direction: 1;         // direction of packet
    uint32_t        v6: 1;                // v6 or not
    uint32_t        outerv6: 1;           // outer v6 or not
    uint32_t        copied: 1;            // don't need to copy
    uint32_t        wasfrag: 1;           // was a fragment
    uint32_t        vlanCopy: 1;          // vlan was copied from packet
    uint32_t        tunnelDepth: 4;       // nesting depth for tunnel dispatch (see ARKIME_PACKET_MAX_TUNNEL_DEPTH)
    uint32_t        ipOffset: 11;         // offset to ip header from start
    uint32_t        outerIpOffset: 11;    // offset to outer ip header from start
    uint32_t        vni: 24;              // vxlan id
    uint32_t        isfrag: 1;            // in the fragPackets of a wasfrag packet
    uint32_t        ipDepth: 4;           // which ip header, 1 is the outermost, part of the frags key
    uint32_t        fragGiveUp: 1;        // its datagram was given up on, don't hold its fragment again
    uint32_t        fragCount: 4;         // how many times it was reassembled, at most ARKIME_PACKET_MAX_TUNNEL_DEPTH
};

// A reassembled datagram is parsed again from the start, and the lengths in the layers around it
// are still those of the fragment that finished it, so those layers go by what is left instead
#define ARKIME_PACKET_OUTER_LEN_STALE(packet) ((packet)->wasfrag && (packet)->ipDepth < (packet)->fragDepth)

// Maximum tunnel/encapsulation nesting depth across IP-in-IP, GRE, ERSPAN,
// VXLAN, etc. Must fit in the tunnelDepth and fragCount bitfields above (4 bits, max 15).
#define ARKIME_PACKET_MAX_TUNNEL_DEPTH 12

typedef struct {
    struct arkimepacket_t   *packet_next, *packet_prev;
    uint32_t                 packet_count;
    ARKIME_LOCK_EXTERN(lock);
    ARKIME_COND_EXTERN(lock);
} ARKIME_CACHE_ALIGN ArkimePacketHead_t;

typedef enum {
    ARKIME_PACKET_DO_PROCESS,
    ARKIME_PACKET_IP_DROPPED,
    ARKIME_PACKET_OVERLOAD_DROPPED,
    ARKIME_PACKET_CORRUPT,
    ARKIME_PACKET_UNKNOWN_ETHER,
    ARKIME_PACKET_UNKNOWN_IP,
    ARKIME_PACKET_IPPORT_DROPPED,
    ARKIME_PACKET_DONT_PROCESS,
    ARKIME_PACKET_DONT_PROCESS_OR_FREE,
    ARKIME_PACKET_DUPLICATE_DROPPED,
    ARKIME_PACKET_MAX
} ArkimePacketRC;

typedef struct {
    ArkimePacketHead_t    packetQ[ARKIME_MAX_PACKET_THREADS];
    int32_t               packetStats[ARKIME_PACKET_MAX]; // can go below 0, see arkime_packet_frags_give_up_process
    uint64_t              totalBytes;
    uint32_t              totalPackets;
    int                   count;
    uint8_t               readerPos; // used by libpcap reader to set readerPos
} ArkimePacketBatch_t;

/******************************************************************************/
// Per-interface link layer info. A single reader slot (fileInfo[readerPos]) can
// describe multiple interfaces: classic pcap and live interfaces have exactly
// one (index 0), while a pcapng file can have many (one per IDB), selected by
// ArkimePacket_t.interfaceIndex (the EPB interface_id).
#define ARKIME_MAX_INTERFACES_PER_FILE 256
// Max number of distinct DLTs Arkime dispatches/compiles BPF for. Must be >=
// the number of entries in the supported-DLT table in packet.c.
#define ARKIME_DLT_MAX 16

// Global counters bumped with ARKIME_THREAD_INCR* by every reader thread.
typedef struct {
    ARKIME_CACHE_ALIGN uint64_t totalPackets;
    uint64_t                    nextLogPackets; // read/written with totalPackets, same line on purpose
    ARKIME_CACHE_ALIGN uint64_t totalBytes;
    ARKIME_CACHE_ALIGN uint64_t totalSessions;
    ARKIME_CACHE_ALIGN uint64_t totalSessionBytes;
    ARKIME_CACHE_ALIGN uint64_t packetStats[ARKIME_PACKET_MAX];
} ARKIME_CACHE_ALIGN ArkimeCounters_t;

extern ArkimeCounters_t       arkimeCounters;

typedef struct {
    uint32_t        dlt;                // data link type
    uint32_t        snaplen;            // snap length
    int             dltIndex;           // index into the supported-DLT table, -1 if unsupported
    uint64_t        blockOffset;        // pcapng: file offset of this interface's IDB (for read-back); else 0
} ArkimeInterfaceInfo_t;

typedef struct {
    char                 *filename;
    char                 *scheme;
    char                 *extra;
    uint64_t              size;
    uint64_t              lastBytes;
    uint64_t              lastPackets;
    struct timeval        lastPacketTime;
    uint32_t              outputId;
    uint32_t              sessionsStarted;
    uint32_t              sessionsPresent;
    uint8_t               didBatch;
    uint8_t               finishWaiting;
    void                 *notifyClientRef; // command-socket --notify: client to receive file-done
    char                 *notifyFilename;  // filename to report in the notification
    uint64_t              notifyBytes;     // totals to report, a pcapng file can span several slots
    uint64_t              notifyPackets;
    ArkimeInterfaceInfo_t interfaces[ARKIME_MAX_INTERFACES_PER_FILE];
    uint16_t              numInterfaces;   // number of populated entries in interfaces[]
    uint8_t               isPcapNG;        // source file was pcapng (multiple interfaces possible)
} ArkimeFileInfo_t;
extern ArkimeFileInfo_t fileInfo[256];
/******************************************************************************/
typedef enum {
    ARKIME_TCPFLAG_SYN = 0,
    ARKIME_TCPFLAG_SYN_ACK,
    ARKIME_TCPFLAG_ACK,
    ARKIME_TCPFLAG_PSH,
    ARKIME_TCPFLAG_FIN,
    ARKIME_TCPFLAG_RST,
    ARKIME_TCPFLAG_URG,
    ARKIME_TCPFLAG_ECE,
    ARKIME_TCPFLAG_CWR,
    ARKIME_TCPFLAG_AE,
    ARKIME_TCPFLAG_SRC_ZERO,
    ARKIME_TCPFLAG_DST_ZERO,
    ARKIME_TCPFLAG_MAX
} ArkimeSesTcpFlags;
/******************************************************************************/
typedef struct arkime_tcp_data {
    struct arkime_tcp_data *td_next, *td_prev;

    ArkimePacket_t *packet;
    uint32_t        seq;
    uint32_t        ack;
    uint16_t        len;
    uint16_t        dataOffset;
} ArkimeTcpData_t;

typedef struct {
    struct arkime_tcp_data *td_next, *td_prev;
    int                     td_count;
    uint32_t                synTime;
    uint32_t                ackTime;
    uint32_t                synSeq[2];
    uint32_t                tcpSeq[2];
    uint32_t                synAckSeq[2];
    uint32_t                synISN[2];
    uint32_t                wndEnd[2];            // highest seq the other side has said it takes from this side
    char                    tcpState[2];
    uint16_t                tcpFlagCnt[ARKIME_TCPFLAG_MAX];
    uint8_t                 srcISNCnt;
    uint8_t                 synSeen          : 2;
    uint8_t                 synAckSeen       : 2;
    uint8_t                 synValidated     : 2;
    uint8_t                 synAckValidated  : 2;
    uint8_t                 wndSeen          : 2; // wndEnd is set
    uint8_t                 wscale[2];            // from the syn and syn-ack, 0xff for not offered
} ArkimeTcpDataHead_t;

#define ARKIME_TCP_STATE_FIN     1
#define ARKIME_TCP_STATE_FIN_ACK 2

/******************************************************************************/
typedef struct arkime_sctp_data {
    struct arkime_sctp_data *sd_next, *sd_prev;

    uint8_t                 *data;
    uint32_t                 len;
    int                      which;
    uint32_t                 tsn;
    uint32_t                 protoId;
    uint16_t                 streamId;
    uint8_t                  flags;
} ArkimeSctpData_t;
/******************************************************************************/
// The parsers of one stream id. SCTP numbers the streams of each direction on its own, but
// protocols usually answer on the id they were asked on, so both directions of an id share them.
typedef struct arkime_sctp_stream {
    ArkimeParserInfo_t      *parserInfo;
    uint16_t                 id;
    uint8_t                  parserLen;
    uint8_t                  parserNum;
    uint8_t                  classified : 2; // per direction
} ArkimeSctpStream_t;
/******************************************************************************/
typedef struct arkime_sctp {
    struct arkime_sctp_data *sd_next, *sd_prev;
    GPtrArray               *streams;
    int                      sd_count;
    uint32_t                 tsn[2];
    uint32_t                 initTag[2];
    uint32_t                 pendingTsn[2];
    uint32_t                 pendingInitTag; // tag in a restart INIT, used once the restart is seen to finish
    uint32_t                 pendingPeerTag; // tag the other side answered the restart INIT with in its INIT ACK
    uint8_t                  pendingDir;     // side that sent the restart INIT
    uint16_t                 streamId;       // stream whose parsers are, or last were, in session->parserInfo
} ArkimeSCTP_t;
/******************************************************************************/
/*
 * SPI Data Storage
 */

// Single linked list
#define ARKIME_SESSION_HASH_SLL 1
// Doubly linked list - Original Arkime way
#define ARKIME_SESSION_HASH_DLL 2
// Open address with ctrl array and probe
#define ARKIME_SESSION_HASH_CTRL_PROBE 3

#define ARKIME_SESSION_HASH ARKIME_SESSION_HASH_SLL

typedef struct arkime_session {
    struct arkime_session *save_next, *save_prev;
    struct arkime_session *q_next, *q_prev;
#if ARKIME_SESSION_HASH == ARKIME_SESSION_HASH_CTRL_PROBE
    uint32_t               ses_slot;
#elif ARKIME_SESSION_HASH == ARKIME_SESSION_HASH_SLL
    struct arkime_session *ses_next;
#elif ARKIME_SESSION_HASH == ARKIME_SESSION_HASH_DLL
    struct arkime_session *ses_next, *ses_prev;
#endif
    uint32_t               ses_hash; // Next to the hash links so a chain walk touches one cache line per node

    uint8_t                sessionId[ARKIME_SESSIONID_LEN];
    uint16_t               port1;    // Here to fill the padding after sessionId
    uint16_t               port2;

    ArkimeField_t        **fields;

    void                  **pluginData;

    ArkimeParserInfo_t    *parserInfo;

    union {
        ArkimeTcpDataHead_t    tcpData;
        ArkimeSCTP_t           sctpData;
    };

    GArray                *filePosArray;
    GArray                *fileLenArray;
    GArray                *fileNumArray;
    char                  *rootId;
    GHashTable            *pythonAttrs;

    struct timeval         firstPacket;
    struct timeval         lastPacket;
    struct in6_addr        addr1;
    struct in6_addr        addr2;
    char                   firstBytes[2][8];

    uint64_t               bytes[2];
    uint64_t               databytes[2];
    uint64_t               totalDatabytes[2];
    uint64_t               saveTime;           // 64 bits so a packet time near 2^32 plus the timeout can't wrap

    uint32_t               lastFileNum;
    uint32_t               packets[2];

    uint16_t               outstandingQueries;
    uint16_t               segments;
    uint16_t               stopSaving;
    union {
        uint8_t                tcpFlagAckCnt[2];
        uint8_t                icmpInfo[2];
    };
    uint16_t               maxFields;
    uint16_t               ethertype;

    uint8_t                consumed[2];
    uint8_t                ipProtocol;
    uint8_t                mProtocol;
    uint8_t                firstBytesLen[2];
    uint8_t                ip_tos;
    uint8_t                tcp_flags;
    uint8_t                parserLen;
    uint8_t                parserNum;
    uint8_t                minSaving;
    uint8_t                thread;

    uint16_t               maxPackets;

    uint16_t               haveTcpSession: 1;
    uint16_t               needSave: 1;
    uint16_t               stopSPI: 1;
    uint16_t               closingQ: 1;
    uint16_t               stopTCP: 1;
    uint16_t               midSave: 1;
    uint16_t               outOfOrder: 2;
    uint16_t               ackedUnseenSegment: 2;
    uint16_t               stopYara: 1;
    uint16_t               diskOverload: 1;
    uint16_t               pq: 1;
    uint16_t               synSet: 2;
    uint16_t               closeValidated: 2; // per direction, saw an in sequence RST or FIN
    uint16_t               inStoppedSave: 1;
    uint16_t               v6: 1;
    uint16_t               outerSeen: 2;   // per direction, saved outer tunnel addresses
    uint16_t               outerTwoWay: 1; // outer tunnel addresses are kept by session side, not as on the wire

#if ARKIME_SESSION_HASH == ARKIME_SESSION_HASH_SLL
    uint16_t               inSessionTable: 1;
#endif
} ArkimeSession_t;

typedef struct arkime_session_head {
    struct arkime_session *save_next, *save_prev;
    struct arkime_session *q_next, *q_prev;
#if ARKIME_SESSION_HASH == ARKIME_SESSION_HASH_CTRL_PROBE
    uint32_t               ses_slot;
#elif ARKIME_SESSION_HASH == ARKIME_SESSION_HASH_SLL
    struct arkime_session *ses_next;
#elif ARKIME_SESSION_HASH == ARKIME_SESSION_HASH_DLL
    struct arkime_session *ses_next, *ses_prev;
#else
#error "Unknown ARKIME_SESSION_HASH"
#endif
    int                    save_count;
    int                    q_count;
    int                    ses_count;
} ArkimeSessionHead_t;

typedef struct {
    char                  *id;
    char                  *key;
    char                  *token;
} ArkimeCredentials_t;

#define ARRAY_LEN(arr) ((int)(sizeof(arr) / sizeof((arr)[0])))

#define ARKIME_TYPE_ALLOC(type) (type *)(malloc(sizeof(type)))
#define ARKIME_TYPE_ALLOC0(type) (type *)(calloc(1, sizeof(type)))
#define ARKIME_TYPE_FREE(type,mem) free(mem)

static inline void *arkime_alloc0_aligned(size_t size)
{
    void *aaPtr;
    int aaRc = posix_memalign(&aaPtr, ARKIME_CACHE_LINE_SIZE, size);
    if (aaRc != 0) {
        printf("posix_memalign failed: %d", aaRc);
        exit(1);
    }
    memset(aaPtr, 0, size);
    return aaPtr;
}
#define ARKIME_TYPE_ALLOC0_ALIGNED(type) (type *)arkime_alloc0_aligned(sizeof(type))

#define ARKIME_SIZE_ALLOC(name, s)  malloc(s)
#define ARKIME_SIZE_ALLOC0(name, s) calloc(s, 1)
#define ARKIME_SIZE_FREE(name, mem) free(mem)
#define ARKIME_SIZE_REALLOC(name, ptr, size) \
    do { \
        const void *_tmp_ptr = realloc((ptr), (size)); \
        if (!_tmp_ptr && (size) > 0) { \
            LOGEXIT("ERROR - Failed to reallocate %s %zu bytes at %s:%d", \
                    name, (size_t)(size), __FILE__, __LINE__); \
        } \
        (ptr) = (void *)_tmp_ptr; \
    } while (0)

// pcap_file_header
typedef struct {
    uint32_t magic;
    uint16_t version_major;
    uint16_t version_minor;
    int32_t  thiszone;  /* gmt to local correction */
    uint32_t sigfigs;   /* accuracy of timestamps */
    uint32_t snaplen;   /* max length saved portion of each pkt */
    uint32_t dlt;       /* data link type - see https://github.com/arkime/arkime/issues/1303#issuecomment-554684749 */
} ArkimePcapFileHdr_t;

typedef struct {
    uint32_t block_type;
    uint32_t block_total_length;
    uint32_t byte_order_magic;
    uint16_t version_major;
    uint16_t version_minor;
    uint64_t section_length;
    // Followed by options, etc.
} ArkimePcapNGFileHdr_t;

#ifndef likely
#define likely(x)       __builtin_expect((x),1)
#endif

#ifndef unlikely
#define unlikely(x)     __builtin_expect((x),0)
#endif

/******************************************************************************/
/*
 * Callback cb definitions
 */
typedef int (*ArkimeWatchFd_func)(gint fd, GIOCondition cond, gpointer data);

typedef void (*ArkimeHttpResponse_cb)(int code, uint8_t *data, int len, gpointer uw);
typedef int (*ArkimeHttpRead_cb)(uint8_t *data, int len, gpointer uw);

typedef void (*ArkimeTag_cb)(void *uw, int tagType, const char *tagName, uint32_t tagValue, gboolean async);

typedef void (*ArkimeSeqNum_cb)(uint32_t seq, gpointer uw);

/******************************************************************************/
extern ARKIME_LOCK_EXTERN(LOG);
#define LOG(...) do { \
    if (config.quiet == FALSE) { \
        ARKIME_LOCK(LOG); \
        time_t _t = time(NULL); \
        char   _b[26]; \
        printf("%15.15s %s:%d %s(): ",\
            ctime_r(&_t, _b) + 4, __FILE__,\
            __LINE__, __FUNCTION__); \
        printf(__VA_ARGS__); \
        printf("\n"); \
        fflush(stdout); \
        ARKIME_UNLOCK(LOG); \
    } \
} while (0) /* no trailing ; */

#define LOGEXIT(...) do { config.quiet = FALSE; LOG(__VA_ARGS__); exit(1); } while (0) /* no trailing ; */
#define CONFIGEXIT(...) do { printf("vvvvvvvvvvvvvvvvvvvvvvvvv IMPORTANT vvvvvvvvvvvvvvvvvvvvvvvvv\n"); printf("FATAL CONFIG ERROR - " __VA_ARGS__); printf("\n^^^^^^^^^^^^^^^^^^^^^^^^^ IMPORTANT ^^^^^^^^^^^^^^^^^^^^^^^^^\n"); exit(1); } while (0) /* no trailing ; */
#define REMOVEDCONFIG(_var,_help) do { if (arkime_config_str(NULL, _var, NULL) != NULL) CONFIGEXIT("Setting '" _var "' removed - " _help); } while (0) /* no trailing ; */

#ifdef __APPLE__
#define ARKIME_STAT_MTIME(sb) (sb).st_mtimespec
#else
#define ARKIME_STAT_MTIME(sb) (sb).st_mtim
#endif

#define LOG_RATE(rate, ...) do { \
    struct timespec ts_current; \
    clock_gettime(CLOCK_MONOTONIC, &ts_current); \
    static time_t last_time = 0; \
    if (config.debug > 1 || ts_current.tv_sec - last_time >= rate) { \
        LOG(__VA_ARGS__); \
        last_time = ts_current.tv_sec; \
    } \
} while (0) /* no trailing ; */


/******************************************************************************/
/* Simple bit macros, assuming uint64_t */

#define BIT_ISSET(bit, bits) ((bits[bit/64] & (1ULL << (bit & 0x3f))) != 0)
#define BIT_SET(bit, bits) bits[bit/64] |= (1ULL << (bit & 0x3f))
#define BIT_CLR(bit, bits) bits[bit/64] &= ~(1ULL << (bit & 0x3f))

/******************************************************************************/
/*
 * main.c
 */

typedef struct {
    time_t                       currentTime;
    time_t                       lastPacketSecs;
} ARKIME_CACHE_ALIGN ArkimeThreadData_t;
extern ArkimeThreadData_t arkimeThreadData[ARKIME_MAX_PACKET_THREADS];

// Return 0 if ready to quit
typedef int (* ArkimeCanQuitFunc)();

#define ARKIME_GIO_READ_COND  (G_IO_IN | G_IO_HUP | G_IO_ERR | G_IO_NVAL)
#define ARKIME_GIO_WRITE_COND (G_IO_OUT | G_IO_HUP | G_IO_ERR | G_IO_NVAL)

gint arkime_watch_fd(gint fd, GIOCondition cond, ArkimeWatchFd_func func, gpointer data);
const uint8_t *arkime_js0n_get(const uint8_t *data, uint32_t len, const char *key, uint32_t *olen);
const uint8_t *arkime_js0n_get_path(const uint8_t *data, uint32_t len, const char **keys, uint32_t *olen);
char *arkime_js0n_get_str(const uint8_t *data, uint32_t len, const char *key);

gboolean arkime_string_add(void *hashv, char *string, gpointer uw, gboolean copy);

uint32_t arkime_string_hash(const void *key);
uint32_t arkime_string_hash_len(const void *key, int len);
uint32_t arkime_string_hash_keyed(const void *key);
uint32_t arkime_string_hash_keyed_len(const void *key, int len);
gboolean arkime_is_loopback_host(const char *host);
int arkime_string_cmp(const void *keyv, const void *elementv);
int arkime_string_ncmp(const void *keyv, const void *elementv);


uint32_t arkime_int_hash(const void *key);
int arkime_int_cmp(const void *keyv, const void *elementv);

int arkime_atoin(const char *str, int len);

const char *arkime_memstr(const char *haystack, int haysize, const char *needle, int needlesize);
const char *arkime_memcasestr(const char *haystack, int haysize, const char *needle, int needlesize);
const char *arkime_gerror_message(const GError *error);

void arkime_free_later(void *ptr, GDestroyNotify cb);

void arkime_add_can_quit(ArkimeCanQuitFunc func, const char *name);

void arkime_quit();

uint32_t arkime_get_next_prime(uint32_t v);
uint32_t arkime_get_next_powerof2(uint32_t v);
void arkime_check_file_permissions(const char *filename);
FILE *arkime_state_file_open(const char *name, const char *mode);

typedef void (*ArkimeCredentialsGet)(const char *service);
void arkime_credentials_register(const char *name, ArkimeCredentialsGet func);
void arkime_credentials_set(const char *id, const char *key, const char *token);
ArkimeCredentials_t *arkime_credentials_get(const char *service, const char *idName, const char *keyName);

#define ARKIME_HAS_NAMED_FUNC(id) (ARKIME_THREAD_ATOMIC_LOAD(arkime_has_named_func) & (1ULL << id))
extern uint64_t arkime_has_named_func;
typedef uint32_t (* ArkimeNamedFunc)(int thread, void *uw, void *cbuw);
uint32_t arkime_add_named_func(const char *name, ArkimeNamedFunc func, void *cbuw);
#define arkime_get_named_func(name) arkime_add_named_func(name, NULL, NULL)
void arkime_call_named_func(uint32_t id, int thread, void *uw);

typedef int (* ArkimeLoadFunc)(const char *path);
void arkime_register_load_extension(const char *extension, ArkimeLoadFunc loadFunc);
void arkime_register_load_extension_dir(const char *extension);
#define arkime_plugins_register_load_extension arkime_register_load_extension
#define arkime_parsers_register_load_extension arkime_register_load_extension
// The 6.x names, so a plugin built against them still compiles
typedef ArkimeLoadFunc ArkimePluginLoadFunc;
typedef ArkimeLoadFunc ArkimeParserLoadFunc;
int  arkime_load_file(const char *path, const char *soInit);
int  arkime_load_dirs(char **dirs, const char *disableKey, const char *soInit, gboolean optional);
void arkime_load_dirs_done();

gboolean arkime_is_main_thread();

char *arkime_ip4tostr(uint32_t ip, char *str, int len);

/******************************************************************************/
/*
 * cloud.c
 */
void arkime_cloud_init();

/******************************************************************************/
/*
 * config.c
 */

void arkime_config_init();
void arkime_config_load_override_ips();
void arkime_config_load_packet_ips();
void arkime_config_add_header(ArkimeStringHashStd_t *hash, char *key, int pos);
void arkime_config_load_header(const char *section, const char *group, const char *helpBase, const char *expBase, const char *aliasBase, const char *dbBase, ArkimeStringHashStd_t *hash, int flags);
void arkime_config_exit();

gchar **arkime_config_section_raw_str_list(GKeyFile *keyfile, const char *section, const char *key, const char *d);
gchar **arkime_config_section_str_list(GKeyFile *keyfile, const char *section, const char *key, const char *d);
gchar *arkime_config_section_str(GKeyFile *keyfile, const char *section, const char *key, const char *d);
gchar **arkime_config_section_keys(GKeyFile *keyfile, const char *section, gsize *keys_len);

gchar *arkime_config_str(GKeyFile *keyfile, const char *key, const char *d);
char  *arkime_config_es_url(const char *url);
gchar **arkime_config_str_list(GKeyFile *keyfile, const char *key, const char *d);
gchar **arkime_config_raw_str_list(GKeyFile *keyfile, const char *key, const char *d);
uint32_t arkime_config_int(GKeyFile *keyfile, const char *key, uint32_t d, uint32_t min, uint32_t max);
char arkime_config_boolean(GKeyFile *keyfile, const char *key, char d);

typedef void (*ArkimeFileChange_cb)(const char *name);
typedef void (*ArkimeFilesChange_cb)(char **names);
typedef void (*ArkimeDirFilesChange_cb)(char **names, gpointer uw);
void arkime_config_monitor_file_msg(const char *desc, char *name, ArkimeFileChange_cb cb, const char *msg);
void arkime_config_monitor_file(const char *desc, char *name, ArkimeFileChange_cb cb);
void arkime_config_monitor_files(const char *desc, char **names, ArkimeFilesChange_cb cb);
void arkime_config_monitor_dir_files(const char *desc, char **entries, const char *suffixes, ArkimeDirFilesChange_cb cb, gpointer uw);

#define ARKIME_CONFIG_CMD_VAR_STR_PTR 16
void arkime_config_register_cmd_var(const char *name, void *var, size_t typelen);

void arkime_config_check(const char *prefix, ...);

/******************************************************************************/
/*
 * command.c
 */

typedef void (* ArkimeCommandFunc)(int argc, char **argv, gpointer cc);

void arkime_command_init();
void arkime_command_start();
void arkime_command_register(const char *name, ArkimeCommandFunc func, const char *help);
void arkime_command_register_opts(const char *name, ArkimeCommandFunc func, const char *help, ...);
void arkime_command_respond(gpointer cc, const char *data, int len);
void arkime_command_client_incref(void *cc);
void arkime_command_client_decref(void *cc);
void arkime_command_notify_file_done(void *clientRef, const char *filename, uint64_t bytes, uint64_t packets);
void arkime_command_notify_file_error(void *clientRef, const char *filename);

/******************************************************************************/
/*
 * db.c
 */

typedef struct {
    char     *country;
    char     *region;
    char     *city;
    char     *asn;
    char     *rir;

    uint32_t asNum;

    uint8_t  countryLen;
    uint8_t  regionLen;
    uint8_t  cityLen;
    uint8_t  asnLen;
} ArkimeGeoInfo_t;

typedef void (*ArkimeDbRow_cb)(const uint8_t *id, int id_len, const uint8_t *doc, int doc_len);
typedef void (*ArkimeDbEachDone_cb)(gboolean ok, gpointer uw);
typedef void (*ArkimeDbShortcut_cb)(const uint8_t *id, int id_len, const uint8_t *doc, int doc_len, gpointer uw);

// The dbUrl, holds the stats, dstats, files, fields and sequence tables, ES by default.
// put and update copy json. put_stats writes this node's stats doc, live captures version it so an older one can't replace a newer one.
// Async answers, sequence, each_async and shortcuts_async, run on the main thread for every db.
// each waits for the table. each_async doesn't: func gets every row and then done is called, maybe before each_async returns, ok is FALSE when the table couldn't be read. each_async can be NULL.
// shortcuts reads the system ip shortcuts with the NULL terminated names from the lookups table, a doc only has
// name, updateTime and system unless full. shortcuts_async answers like each_async. Either can be NULL.
typedef struct {
    void     (*put)(const char *table, const char *id, const char *json, int len, gboolean sync, int priority);
    void     (*put_stats)(const char *json, int len, gboolean sync, int priority);
    void     (*update)(const char *table, const char *id, const char *json, int len, int priority);
    void     (*del)(const char *table, const char *id);
    void     (*sequence)(const char *name, ArkimeSeqNum_cb func, gpointer uw);
    uint32_t (*sequence_sync)(const char *name);
    gboolean (*each)(const char *table, ArkimeDbRow_cb func);
    void     (*each_async)(const char *table, ArkimeDbRow_cb func, ArkimeDbEachDone_cb done, gpointer uw);
    gboolean (*shortcuts)(char **names, gboolean full, ArkimeDbShortcut_cb func, gpointer uw);
    void     (*shortcuts_async)(char **names, gboolean full, ArkimeDbShortcut_cb func, ArkimeDbEachDone_cb done, gpointer uw);
    gboolean (*file_exists)(const char *node, const char *name, uint32_t *num);
    int      (*queue_length)(void);
    int      (*queue_length_best)(void);
    void     (*exit)(void);
} ArkimeClusterDb_t;

typedef const ArkimeClusterDb_t *(*ArkimeClusterDbInit)(const char *url);

// The tables a cluster db writer creates, the same layout as COLLECTION_OPTIONS in viewer/db.cluster.js.
// A typed table keeps every field in its own column, the others are json docs with the indexed fields as columns.
// type is the ES mapping type: keyword, ip, boolean, short, long, date or float.
enum {
    ARKIME_DB_INDEXED = 1,
    ARKIME_DB_INDEXED_SORT,     // also sorted on, descending
    ARKIME_DB_INDEXED_WILDCARD  // also searched with *wildcards*
};
typedef struct {
    const char *field;
    const char *type;
    int         indexed;
} ArkimeDbField_t;

typedef struct {
    const char            *name;   // without the dbPrefix
    gboolean               typed;
    const ArkimeDbField_t *fields; // ends with a NULL field
} ArkimeDbTable_t;

// Ends with a NULL name
const ArkimeDbTable_t *arkime_db_cluster_tables();

// The sessionsDbUrl, or dbUrl when it isn't set. Every member can be NULL.
// check exits when the db isn't set up and returns its schema version, health runs every 30 seconds
// and health_ms is how long the last one took, dropped counts writes given up on.
typedef struct {
    int      (*check)(void);
    void     (*health)(gboolean first);
    uint64_t (*health_ms)(void);
    int      (*queue_length)(void);
    uint64_t (*dropped)(void);
    void     (*exit)(void);
} ArkimeSessionsDb_t;

// A rootPlugins plugin can add a dbUrl or sessionsDbUrl scheme, they load before arkime_db_init picks one.
// A sessions init sets up sending the sessions with arkime_db_set_send_bulk2.
typedef const ArkimeSessionsDb_t *(*ArkimeSessionsDbInit)(const char *url);

#define ARKIME_MIN_DB_VERSION 85
// The schema version that added the detections indices
#define ARKIME_DETECTIONS_DB_VERSION 91
extern int arkimeClusterDbVersion;

void     arkime_db_cluster_register(char *scheme, ArkimeClusterDbInit init);
void     arkime_db_sessions_register(char *scheme, ArkimeSessionsDbInit init);
void     arkime_db_init();
int      arkime_db_queue_length();
int      arkime_db_cluster_queue_length();
int      arkime_db_queue_length_best();
void    *arkime_db_es_server();
gboolean arkime_db_cluster_each(const char *table, ArkimeDbRow_cb func);
void     arkime_db_cluster_each_async(const char *table, ArkimeDbRow_cb func, ArkimeDbEachDone_cb done, gpointer uw);
gboolean arkime_db_cluster_shortcuts(char **names, gboolean full, ArkimeDbShortcut_cb func, gpointer uw);
void     arkime_db_cluster_shortcuts_async(char **names, gboolean full, ArkimeDbShortcut_cb func, ArkimeDbEachDone_cb done, gpointer uw);
void     arkime_db_cluster_put(const char *table, const char *id, const char *json, int len);
void     arkime_db_cluster_update(const char *table, const char *id, const char *json, int len);
void     arkime_db_set_tokens_enabled(gboolean enabled);
gboolean arkime_db_tokens_enabled(void);
void     arkime_db_set_tokens_field(int pos, const char *tokensKey);
void     arkime_db_export_tokens_str(BSB *jbsb, const char *str);
char    *arkime_db_create_file_full(const struct timeval *firstPacket, const char *name, uint64_t size, int locked, uint32_t *id, ...);
void     arkime_db_save_session(ArkimeSession_t *session, int final);
void     arkime_db_add_override_ip(char *str, ArkimeIpInfo_t *ii);
void     arkime_db_install_override_ip();
void     arkime_db_add_field(const char *group, const char *kind, const char *expression, const char *friendlyName, const char *dbField, const char *help, int haveap, va_list ap);
void     arkime_db_delete_field(const char *expression);
void     arkime_db_update_field(const char *expression, const char *name, const char *value);
void     arkime_db_delete_file(uint32_t fileid);
void     arkime_db_update_file(uint32_t fileid, uint64_t filesize, uint64_t packetsSize, uint32_t packets, const struct timeval *lastPacket, uint32_t sessionsStarted, uint32_t sessionsPresent);
gboolean arkime_db_file_exists(const char *filename, uint32_t *outputId);
gboolean arkime_db_valid_rir(const char *rir);
void     arkime_db_exit();
void     arkime_db_oui_lookup(int field, ArkimeSession_t *session, const uint8_t *mac);
void     arkime_db_geo_lookup6(ArkimeSession_t *session, struct in6_addr addr, ArkimeGeoInfo_t *geo);
gchar   *arkime_db_community_id(const ArkimeSession_t *session);
gchar   *arkime_db_community_id_icmp(const ArkimeSession_t *session);
void     arkime_db_js0n_str(BSB *bsb, uint8_t *in, gboolean utf8);
void     arkime_db_js0n_str_unquoted(BSB *bsb, uint8_t *in, int len, gboolean utf8);
void     arkime_db_memory_info(int refresh, uint64_t *memBytes, float *memPercent);
uint64_t arkime_memory_total();


// Replace how SPI data is sent to ES.
// The implementation must either call arkime_http_free_buffer or another arkime_http routine that frees the buffer
typedef void (* ArkimeDbSendBulkFunc)(char *json, int len);
// bulkHeader - include the bulk header
// indexInDoc - add sessionIndex field to doc where arkime would index doc
// maxDocs - max docs per call
void     arkime_db_set_send_bulk2(ArkimeDbSendBulkFunc func, gboolean bulkHeader, gboolean indexInDoc, uint16_t maxDocs);
void     arkime_db_set_send_bulk(ArkimeDbSendBulkFunc func);

/******************************************************************************/
/*
 * dedup.c
 */

void arkime_dedup_init();
void arkime_dedup_exit();
int arkime_dedup_should_drop(const ArkimePacket_t *packet, int headerLen);
void arkime_dedup_perf_stats(GString *out, gboolean all);

/******************************************************************************/
/*
 * drophash.c
 */

typedef struct arkimedrophashitem_t  ArkimeDropHashItem_t;
typedef struct arkimedrophash_t      ArkimeDropHash_t;
typedef struct arkimedrophashgroup_t ArkimeDropHashGroup_t;
struct arkimedrophashgroup_t {
    ArkimeDropHashItem_t *dhg_next, *dhg_prev;
    int                   dhg_count;
    int                   changed;
    char                 *file;
    char                  keyLen;
    ArkimeDropHash_t     *drops[0x10000];
    ARKIME_LOCK_EXTERN(lock);
};


void arkime_drophash_init(ArkimeDropHashGroup_t *group, const char *file, int keyLen);
int arkime_drophash_add(ArkimeDropHashGroup_t *group, int port, const void *key, uint32_t current, uint32_t goodFor);
int arkime_drophash_should_drop(ArkimeDropHashGroup_t *group, int port, const void *key, uint32_t current);
void arkime_drophash_delete(ArkimeDropHashGroup_t *group, int port, const void *key);
void arkime_drophash_save(ArkimeDropHashGroup_t *group);
void arkime_drophash_expire(ArkimeDropHashGroup_t *group, uint32_t current);

/******************************************************************************/
/*
 * parsers.c
 */
typedef struct {
    uint32_t pc, tag, len;
    const uint8_t *value;
} ArkimeASNSeq_t;

#define ARKIME_PARSERS_HAS_NAMED_FUNC(id) (arkime_parsers_has_named_func & (1ULL << id))
extern uint64_t arkime_parsers_has_named_func;
void arkime_parsers_init();
void arkime_parsers_initial_tag(ArkimeSession_t *session);
uint8_t *arkime_parsers_asn_get_tlv(BSB *bsb, uint32_t *apc, uint32_t *atag, uint32_t *alen);
int arkime_parsers_asn_get_sequence(ArkimeASNSeq_t *seqs, int maxSeq, const uint8_t *data, int len, gboolean wrapper);
const char *arkime_parsers_asn_sequence_to_string(ArkimeASNSeq_t *seq, int *len);
int arkime_parsers_asn_sequence_to_int(ArkimeASNSeq_t *seq);
void arkime_parsers_asn_decode_oid(char *buf, int bufsz, const uint8_t *oid, int len);
uint64_t arkime_parsers_asn_parse_time(ArkimeSession_t *session, uint32_t tag, uint8_t *value, uint32_t len);
int  arkime_parsers_ntlm_decode(ArkimeSession_t *session, const uint8_t *buf, uint32_t len);
void arkime_parsers_ntlm_result(ArkimeSession_t *session, gboolean success);
int  arkime_parsers_ntlm_decode_base64(ArkimeSession_t *session, const char *b64, int b64len);
const uint8_t *arkime_parsers_spnego_ntlmssp(const uint8_t *data, uint32_t len, uint32_t *ntlmLen);
void arkime_parsers_classify_tcp(ArkimeSession_t *session, const uint8_t *data, int remaining, int which);
void arkime_parsers_classify_udp(ArkimeSession_t *session, const uint8_t *data, int remaining, int which);
void arkime_parsers_classify_sctp(ArkimeSession_t *session, uint32_t protocol, const uint8_t *data, int remaining, int which);
void arkime_parsers_exit();

const char *arkime_parsers_magic(ArkimeSession_t *session, int field, const char *data, int len);

typedef void (* ArkimeClassifyFunc)(ArkimeSession_t *session, const uint8_t *data, int remaining, int which, void *uw);

void  arkime_parsers_unregister(ArkimeSession_t *session, void *uw);
// Returns FALSE if the parser couldn't be registered, ffunc has then already been called on uw
gboolean arkime_parsers_register2(ArkimeSession_t *session, ArkimeParserFunc func, void *uw, ArkimeParserFreeFunc ffunc, ArkimeParserSaveFunc sfunc);
#define arkime_parsers_register(session, func, uw, ffunc) arkime_parsers_register2(session, func, uw, ffunc, NULL)
// Put the new parser in the slot of the one owning oldUw, so a parser switching protocols
// mid segment isn't followed by the new parser seeing the same segment again. The old parser
// is freed, so its caller must return right away. Returns FALSE and frees uw if oldUw isn't registered
gboolean arkime_parsers_replace(ArkimeSession_t *session, void *oldUw, ArkimeParserFunc func, void *uw, ArkimeParserFreeFunc ffunc, ArkimeParserSaveFunc sfunc);
gboolean arkime_parsers_has_registered(const ArkimeSession_t *session, ArkimeParserFunc func);

void  arkime_parsers_classifier_register_tcp_internal(const char *name, void *uw, int offset, const uint8_t *match, int matchlen, ArkimeClassifyFunc func, size_t sessionsize, int apiversion);
#define arkime_parsers_classifier_register_tcp(name, uw, offset, match, matchlen, func) arkime_parsers_classifier_register_tcp_internal(name, uw, offset, match, matchlen, func, sizeof(ArkimeSession_t), ARKIME_API_VERSION)

void  arkime_parsers_classifier_register_udp_internal(const char *name, void *uw, int offset, const uint8_t *match, int matchlen, ArkimeClassifyFunc func, size_t sessionsize, int apiversion);
#define arkime_parsers_classifier_register_udp(name, uw, offset, match, matchlen, func) arkime_parsers_classifier_register_udp_internal(name, uw, offset, match, matchlen, func, sizeof(ArkimeSession_t), ARKIME_API_VERSION)

void  arkime_parsers_classifier_register_sctp_protocol_internal(const char *name, void *uw, uint32_t protocol, ArkimeClassifyFunc func, size_t sessionsize, int apiversion);
#define arkime_parsers_classifier_register_sctp_protocol(name, uw, protocol, func) arkime_parsers_classifier_register_sctp_protocol_internal(name, uw, protocol, func, sizeof(ArkimeSession_t), ARKIME_API_VERSION)

void  arkime_parsers_classifier_register_sctp_internal(const char *name, void *uw, int offset, const uint8_t *match, int matchlen, ArkimeClassifyFunc func, size_t sessionsize, int apiversion);
#define arkime_parsers_classifier_register_sctp(name, uw, offset, match, matchlen, func) arkime_parsers_classifier_register_sctp_internal(name, uw, offset, match, matchlen, func, sizeof(ArkimeSession_t), ARKIME_API_VERSION)

#define  ARKIME_PARSERS_PORT_UDP_SRC 0x01
#define  ARKIME_PARSERS_PORT_UDP_DST 0x02
#define  ARKIME_PARSERS_PORT_UDP     (ARKIME_PARSERS_PORT_UDP_SRC | ARKIME_PARSERS_PORT_UDP_DST)
#define  ARKIME_PARSERS_PORT_TCP_SRC 0x04
#define  ARKIME_PARSERS_PORT_TCP_DST 0x08
#define  ARKIME_PARSERS_PORT_TCP     (ARKIME_PARSERS_PORT_TCP_SRC | ARKIME_PARSERS_PORT_TCP_DST)
#define  ARKIME_PARSERS_PORT_SCTP_SRC 0x10
#define  ARKIME_PARSERS_PORT_SCTP_DST 0x20
#define  ARKIME_PARSERS_PORT_SCTP     (ARKIME_PARSERS_PORT_SCTP_SRC | ARKIME_PARSERS_PORT_SCTP_DST)

void  arkime_parsers_classifier_register_port_internal(const char *name, void *uw, uint16_t port, uint32_t type, ArkimeClassifyFunc func, size_t sessionsize, int apiversion);
#define arkime_parsers_classifier_register_port(name, uw, port, type, func) arkime_parsers_classifier_register_port_internal(name, uw, port, type, func, sizeof(ArkimeSession_t), ARKIME_API_VERSION)

void  arkime_print_hex_string(const uint8_t *data, unsigned int length);
char *arkime_sprint_hex_string(char *buf, const uint8_t *data, unsigned int length);

// Two lower case hex digits for every byte value. Use these instead of a %02x or %04x, which are a lot slower.
extern uint8_t arkime_char_to_hexstr[256][3];

static inline void arkime_bsb_export_hex8(BSB *bsb, uint8_t val)
{
    BSB_EXPORT_ptr(*bsb, arkime_char_to_hexstr[val], 2);
}

static inline void arkime_bsb_export_hex16(BSB *bsb, uint16_t val)
{
    arkime_bsb_export_hex8(bsb, val >> 8);
    arkime_bsb_export_hex8(bsb, val & 0xff);
}

// aa:bb:cc, buf must hold length * 3 bytes and length can't be 0
static inline char *arkime_sprint_hex_colon_string(char *buf, const uint8_t *data, unsigned int length)
{
    for (unsigned int i = 0; i < length; i++) {
        memcpy(buf + i * 3, arkime_char_to_hexstr[data[i]], 2);
        buf[i * 3 + 2] = ':';
    }
    buf[length * 3 - 1] = 0;
    return buf;
}

// AABBCC, buf must hold length * 2 + 1 bytes
static inline char *arkime_sprint_hex_upper_string(char *buf, const uint8_t *data, unsigned int length)
{
    arkime_sprint_hex_string(buf, data, length);
    for (unsigned int i = 0; i < length * 2; i++) {
        buf[i] = g_ascii_toupper(buf[i]);
    }
    return buf;
}

#define STRLEN(str) (sizeof(str) - 1)

#define CLASSIFY_TCP(name, offset, bytes, cb) arkime_parsers_classifier_register_tcp(name, name, offset, (uint8_t *)bytes, sizeof(bytes) - 1, cb);
#define CLASSIFY_UDP(name, offset, bytes, cb) arkime_parsers_classifier_register_udp(name, name, offset, (uint8_t *)bytes, sizeof(bytes) - 1, cb);

typedef uint32_t (* ArkimeParsersNamedFunc)(ArkimeSession_t *session, const uint8_t *data, int len, void *uw);
typedef uint32_t (* ArkimeParsersNamedFunc2)(ArkimeSession_t *session, const uint8_t *data, int len, void *uw, void *cbuw);
uint32_t arkime_parsers_add_named_func(const char *name, ArkimeParsersNamedFunc func);
uint32_t arkime_parsers_add_named_func2(const char *name, ArkimeParsersNamedFunc2 func, void *cbuw);
#define arkime_parsers_get_named_func(name) arkime_parsers_add_named_func(name, NULL)
void arkime_parsers_call_named_func(uint32_t id, ArkimeSession_t *session, const uint8_t *data, int len, void *uw);

/******************************************************************************/
/*
 * events.c
 */
#define ARKIME_EVENT_MAX         256
#define ARKIME_EVENT_MAX_ARGS    12
#define ARKIME_EVENT_MAX_FILTERS 4

typedef struct {
    const char *str;  // 's' and 'b' arguments, not NUL terminated
    int64_t     num;  // 'i' arguments
    int         len;
    char        type; // 's' string, 'i' number or 'b' bytes
} ArkimeEventArg_t;

// The arguments of ARKIME_EVENT_FIRE, in the order the event defines them
#define ARKIME_EVENT_STR(s, l) { .str = (s), .len = (l), .type = 's' }
#define ARKIME_EVENT_INT(n)    { .num = (n), .type = 'i' }
#define ARKIME_EVENT_BYTES(s, l) { .str = (const char *)(s), .len = (l), .type = 'b' }
// A NUL terminated string, NULL is ""
static inline ArkimeEventArg_t ARKIME_EVENT_CSTR(const char *s)
{
    return (ArkimeEventArg_t) { .str = s ? s : "", .len = s ? (int)strlen(s) : 0, .type = 's' };
}

typedef void (* ArkimeEventCb)(ArkimeSession_t *session, int event, const ArkimeEventArg_t *args, int nargs, void *uw);

// Check before doing any work to build an event, most events have no listeners
extern uint16_t arkimeEventListeners[ARKIME_EVENT_MAX];
#define ARKIME_EVENT_HAS_LISTENERS(id) (arkimeEventListeners[id] != 0)

// Fires the event when something listens, the arguments aren't evaluated when nothing does
#define ARKIME_EVENT_FIRE(id, session, ...) do { \
    if (ARKIME_EVENT_HAS_LISTENERS(id)) { \
        const ArkimeEventArg_t _args[] = { __VA_ARGS__ }; \
        arkime_event_fire(id, session, _args, (int)(sizeof(_args) / sizeof(_args[0]))); \
    } \
} while (0)

int         arkime_event_define(const char *name, const char *spec);
int         arkime_event_subscribe(const char *name, int numFilters, const char **filterArgs, const char **filterValues, ArkimeEventCb cb, void *uw);
gboolean    arkime_event_wants_str(int id, int arg, const char *str, int len);
void        arkime_event_fire(int id, ArkimeSession_t *session, const ArkimeEventArg_t *args, int nargs);
void        arkime_event_check();
void        arkime_event_exit();

extern int  arkimeSessionNewEvent;

/******************************************************************************/
/*
 * nets.c
 */
typedef struct arkime_nets ArkimeNets_t;

// arkime_nets_get once at start up, the set it returns stays current as its shortcuts change
ArkimeNets_t *arkime_nets_get(const char *spec);
ArkimeNets_t *arkime_config_nets(const char *key, const char *defaultSpec);
gboolean      arkime_nets_has(const ArkimeNets_t *nets, const struct in6_addr *addr);
gboolean      arkime_nets_has_str(const ArkimeNets_t *nets, const char *ip);
char         *arkime_nets_rules_use(const char *name);
void          arkime_nets_rules_unuse();
void          arkime_nets_init();
void          arkime_nets_exit();

/******************************************************************************/
/*
 * decompress.c
 */
typedef struct arkime_decompress ArkimeDecompress_t;
typedef gboolean (*ArkimeDecompress_cb)(const uint8_t *data, int len, void *uw);

ArkimeDecompress_t *arkime_decompress_new(const char *encoding, int len);
gboolean arkime_decompress_data(ArkimeDecompress_t *d, const uint8_t *data, int len, ArkimeDecompress_cb cb, void *uw);
gboolean arkime_decompress_finished(const ArkimeDecompress_t *d);
void     arkime_decompress_free(ArkimeDecompress_t *d);

/******************************************************************************/
/*
 * detections.c
 */
#define ARKIME_DETECTION_SCOPE_SESSION 0
#define ARKIME_DETECTION_SCOPE_SRC     1
#define ARKIME_DETECTION_SCOPE_DST     2
#define ARKIME_DETECTION_SCOPE_PAIR    3
#define ARKIME_DETECTION_SCOPE_GLOBAL  4

// The free-form evidence of one detection, a json object built with the evidence calls
typedef struct {
    BSB      bsb;
    uint8_t  buf[4096];
    int      num;
} ArkimeDetectionEvidence_t;

void        arkime_detections_init();
void        arkime_detections_exit();

/* detectionsDir loaders, for a kind of file a plugin reads, such as a rules format. suffixes is ; separated.
 * Each file goes to the first loader for its suffix whose claim returns TRUE, a NULL claim
 * takes every file with the suffix. A suffix that overlaps one capture already loads, such as
 * .lua, .py, .so or .rules.yml, exits, and the yara and detection tuning files go to none. load gets the files it won, NULL terminated, at start,
 * when they change and when the detection tuning changes, so it runs many times: subscribe to
 * an event at most once, there is no unsubscribe. Register from a plugin's init.
 */
typedef gboolean (*ArkimeDetectionsDirClaim_cb)(const char *path, gpointer uw);
typedef void (*ArkimeDetectionsDirLoad_cb)(char **paths, gpointer uw);
void        arkime_detections_dir_register(const char *desc, const char *suffixes, ArkimeDetectionsDirClaim_cb claim, ArkimeDetectionsDirLoad_cb load, gpointer uw);
void        arkime_detections_dir_start();
void        arkime_detections_dir_reload();
gboolean    arkime_detections_dir_skip(const char *path);
#define ARKIME_DETECTION_MAX_RULES (1024 * 1024)
// Where a rule came from, for tuning to match on
typedef struct {
    const char *file;
    const char *sigmaLevel;
    const char *sigmaStatus;
    const char *sigmaTags;    // comma separated
    const char *definition;   // the rule's expression, fields or bpf, for the record
} ArkimeDetectionSource_t;

int         arkime_detection_define(const char *id, const char *spec);
int         arkime_detection_define_rules(const char *id, const char *spec, const ArkimeDetectionSource_t *src);
gboolean    arkime_detection_rule_disabled(int ruleNum);
void        arkime_detection_loading_file(const char *path);
gboolean    arkime_detection_tuned_off(const char *id, const char *spec, const ArkimeDetectionSource_t *src);
gboolean    arkime_detection_spec_ok(const char *what, const char *spec);
void        arkime_detection_tuning_use(void *tuning, GDestroyNotify freeFunc);
void        arkime_detection_tuning_counts(int *disabled, int *reenabled, int *modified, int *excepted);
char       *arkime_rules_tuning_apply(void *tuning, const char *id, const char *spec, const ArkimeDetectionSource_t *src, gboolean *disabled, gboolean *reenabled, GPtrArray **excepts);
const char *arkime_rules_tuning_excepted(const GPtrArray *excepts, ArkimeSession_t *session);
int         arkime_detection_rule_count();
const char *arkime_detection_rule_id(int rule);
void        arkime_detection_evidence_init(ArkimeDetectionEvidence_t *ev);
void        arkime_detection_evidence_str(ArkimeDetectionEvidence_t *ev, const char *key, const char *str, int len);
void        arkime_detection_evidence_str_array(ArkimeDetectionEvidence_t *ev, const char *key, const char **strs, const int *lens, int n);
void        arkime_detection_evidence_int(ArkimeDetectionEvidence_t *ev, const char *key, int64_t value);
void        arkime_detection_evidence_int_array(ArkimeDetectionEvidence_t *ev, const char *key, const int64_t *values, int n);
void        arkime_detection_evidence_double(ArkimeDetectionEvidence_t *ev, const char *key, double value);
void        arkime_detection_evidence_bool(ArkimeDetectionEvidence_t *ev, const char *key, gboolean value);
gboolean    arkime_detection_add(ArkimeSession_t *session, int rule, const char *msg, int msgLen, const ArkimeDetectionEvidence_t *ev, const char *identifier, int identifierLen);
void        arkime_detection_session_save(ArkimeSession_t *session, int final);
int         arkime_counter_define(const char *name, int windowSeconds, int maxKeys);
uint32_t    arkime_counter_add(int counter, const ArkimeSession_t *session, const char *key, int keyLen, uint32_t inc);
uint32_t    arkime_counter_add_unique(int counter, const ArkimeSession_t *session, const char *key, int keyLen, const char *value, int valueLen);

void arkime_parsers_register_sub(const char *parserName, const char *hexKey, ArkimeParserFunc func, void *uw);
int  arkime_parsers_add_protocol_cb(ArkimeSession_t *session, void *uw, const uint8_t *data, int remaining, int which);
GHashTable *arkime_parsers_get_sub(const char *parserName);

ArkimeParserBuf_t *arkime_parser_buf_create();
ArkimeParserBuf_t *arkime_parser_buf_create2(uint16_t initialSize, uint16_t maxSize);
int arkime_parser_buf_add(ArkimeParserBuf_t *pb, int which, const uint8_t *data, int len);
int arkime_parser_buf_put(ArkimeParserBuf_t *pb, int which, int offset, const uint8_t *data, int len);
int arkime_parser_buf_del(ArkimeParserBuf_t *pb, int which, int len);
void arkime_parser_buf_skip(ArkimeParserBuf_t *pb, int which, int skip);
// Bits in flags of a buffer holding a TLS or DTLS handshake
#define ARKIME_PARSERS_TLS_CLIENT(which)        (0x01 << (which))
#define ARKIME_PARSERS_TLS_CLIENT_HELLO         0x04 // a ClientHello said which side
#define ARKIME_PARSERS_TLS_IS_CLIENT(pb, which) ((pb)->flags & ARKIME_PARSERS_TLS_CLIENT(which))
void arkime_parsers_tls_set_client(ArkimeParserBuf_t *pb, int which, uint8_t handshakeType);
int arkime_parsers_tls_handshake(ArkimeSession_t *session, ArkimeParserBuf_t *pb, int which);
gboolean arkime_parsers_classify_starttls(ArkimeSession_t *session, const uint8_t *data, int remaining, int which);
void arkime_parser_buf_compact(ArkimeParserBuf_t *pb, int which);
void arkime_parser_buf_free(ArkimeParserBuf_t *pb);
void arkime_parser_buf_session_free(ArkimeSession_t *session, void *uw);

/******************************************************************************/
/*
 * http.c
 */

typedef void (*ArkimeHttpHeader_cb)(char *url, const char *field, const char *value, int valueLen, gpointer uw);


#define ARKIME_HTTP_BUFFER_SIZE 10000

void arkime_http_init();

uint8_t *arkime_http_send_sync(void *serverV, const char *method, const char *key, int32_t key_len, char *data, uint32_t data_len, char **headers, size_t *return_len, int *code);
gboolean arkime_http_send(void *serverV, const char *method, const char *key, int32_t key_len, char *data, uint32_t data_len, char **headers, gboolean droppable, ArkimeHttpResponse_cb func, gpointer uw);

#define ARKIME_HTTP_PRIORITY_BEST      0
#define ARKIME_HTTP_PRIORITY_NORMAL    1
#define ARKIME_HTTP_PRIORITY_DROPPABLE 2
gboolean arkime_http_schedule(void *serverV, const char *method, const char *key, int32_t key_len, char *data, uint32_t data_len, char **headers, int priority, ArkimeHttpResponse_cb func, gpointer uw);

gboolean arkime_http_schedule2(void *serverV, const char *method, const char *key, int32_t key_len, char *data, uint32_t data_len, char **headers, int priority, ArkimeHttpResponse_cb func, ArkimeHttpRead_cb, gpointer uw);


uint8_t *arkime_http_get(void *server, const char *key, int key_len, size_t *mlen);
#define arkime_http_get_buffer(size) ARKIME_SIZE_ALLOC(buffer, size)
#define arkime_http_free_buffer(b) ARKIME_SIZE_FREE(buffer, b)
#define arkime_http_free_response(b) free(b)
void arkime_http_exit();
int arkime_http_queue_length(const void *server);
int arkime_http_queue_length_best(const void *server);
uint64_t arkime_http_dropped_count(const void *server);
void arkime_http_perf_stats(GString *out);

char *arkime_http_redact_url(const char *urls);
void *arkime_http_create_server(const char *hostnames, int maxConns, int maxOutstandingRequests, int compress);
void *arkime_http_get_or_create_server(const char *name, const char *hostnames, int maxConns, int maxOutstandingRequests, int compress, int *isNew);

void arkime_http_set_retries(void *server, uint16_t retries);
void arkime_http_set_timeout(void *serverV, uint64_t timeout);
void arkime_http_set_stall_timeout(void *serverV, uint32_t secs);
void arkime_http_set_client_cert(void *serverV, char *clientCert, char *clientKey, char *clientKeyPass);
void arkime_http_set_print_errors(void *server);
void arkime_http_set_dont_free_response(void *server);
void arkime_http_set_headers(void *server, char **headers);
void arkime_http_set_insecure(void *server, gboolean insecure);
void arkime_http_set_ca_trust_file(void *server, const char *caTrustFile);
void arkime_http_set_header_cb(void *server, ArkimeHttpHeader_cb cb);
void arkime_http_set_userpwd(void *server, const char *userpwd);
void arkime_http_set_aws_sigv4(void *server, const char *aws_sigv4);
void arkime_http_free_server(void *server);

gboolean arkime_http_is_arkime(uint32_t hash, uint8_t *sessionId);

/******************************************************************************/
/*
 * session.c
 */

typedef enum {
    ARKIME_TRACKING_NONE,
    ARKIME_TRACKING_VLAN,
    ARKIME_TRACKING_VNI
} ArkimeSessionIdTracking;

void     arkime_session_id_tracking_init();
void     arkime_session_id_tracking(uint8_t *out, uint16_t vlan, uint32_t vni);
void     arkime_session_id(uint8_t *sessionId, uint32_t addr1, uint16_t port1, uint32_t addr2, uint16_t port2, uint16_t vlan, uint32_t vni);
void     arkime_session_id6(uint8_t *sessionId, const uint8_t *addr1, uint16_t port1, const uint8_t *addr2, uint16_t port2, uint16_t vlan, uint32_t vni);
void     arkime_session_id_ether(uint8_t *sessionId, const ArkimePacket_t *packet, int nbytes);
char    *arkime_session_id_string(const uint8_t *sessionId, char *buf);
char    *arkime_session_pretty_string(ArkimeSession_t *session, char *buf, int len);

uint32_t arkime_session_hash(const void *key);

// Packet thread from the high hash bits (fastrange), the low bits pick the session bucket
#define ARKIME_SESSION_HASH_THREAD(hash) ((uint32_t)(((uint64_t)(hash) * (uint32_t)config.packetThreads) >> 32))

ArkimeSession_t *arkime_session_find_or_create(int mProtocol, uint32_t hash, const uint8_t *sessionId, int *isNew);

void     arkime_session_init();
void     arkime_session_config();
void     arkime_session_mprotocol_init(int mProtocol);
void     arkime_session_exit();
void     arkime_session_add_protocol(ArkimeSession_t *session, const char *protocol);
void     arkime_session_confirm_protocol(ArkimeSession_t *session, const char *protocol);
// TCP only, the side that sent the SYN-ACK, so data from it is the server's
#define  ARKIME_SESSION_IS_SERVER(session, which) ((which) == 1 && ((session)->tcpData.synAckSeen & 0x2))
// Can this side's reply confirm a protocol, requestSides is a bit for each side that sent a request.
// Not a side that sent one itself. A side whose peer did is the server whatever the handshake says,
// a reverse proxy turns them around. Else the handshake says, and without one it can, a capture can
// start after the handshake.
#define  ARKIME_SESSION_CAN_REPLY(session, which, requestSides) \
    (!((requestSides) & (1 << (which))) && \
     (((requestSides) & (1 << ((which) ^ 1))) || !((session)->tcpData.synAckSeen & 0x2) || (which) == 1))
void     arkime_session_add_encrypted(ArkimeSession_t *session, const char *protocol);

// Quantum resistance of a key exchange, a bit each so a parser can collect what a client offers
#define ARKIME_KEX_CLASSICAL 0x01 // none: rsa, dh, ecdh
#define ARKIME_KEX_HYBRID    0x02 // a post-quantum KEM combined with a classical exchange
#define ARKIME_KEX_PQC       0x04 // a post-quantum KEM alone
#define ARKIME_KEX_UNKNOWN   0x08 // a method the parser has no name for, so it can't say which
void     arkime_session_add_kex(ArkimeSession_t *session, int kex);
void     arkime_session_add_kex_offer(ArkimeSession_t *session, int kexs);
gboolean arkime_session_has_protocol(ArkimeSession_t *session, const char *protocol);
gboolean arkime_session_rm_protocol(ArkimeSession_t *session, const char *protocol);
void     arkime_session_add_tag(ArkimeSession_t *session, const char *tag);

#define  arkime_session_incr_outstanding(session) (session)->outstandingQueries++
gboolean arkime_session_decr_outstanding(ArkimeSession_t *session);

void     arkime_session_mark_for_close(ArkimeSession_t *session);
void     arkime_session_flip_src_dst(ArkimeSession_t *session);
void     arkime_session_swap_sctp_parsers(ArkimeSession_t *session, ArkimeSctpStream_t *stream);
void     arkime_session_save_sctp_streams(ArkimeSession_t *session, int final);

void     arkime_session_mid_save(ArkimeSession_t *session, uint64_t tv_sec);

int      arkime_session_watch_count(int mProtocol); // -1 for all mProtocols
int      arkime_session_idle_seconds(int mProtocol);
int      arkime_session_close_outstanding();

void     arkime_session_flush();
void     arkime_session_flush_internal(int thread);
uint32_t arkime_session_monitoring();
void     arkime_session_process_commands(int thread);

int      arkime_session_need_save_outstanding();
int      arkime_session_cmd_outstanding();
void     arkime_session_perf_stats(GString *out, gboolean all);
#define ARKIME_PERF_TIME_LEN 20
const char *arkime_perf_time(char *buf, time_t t, gboolean human);

typedef enum {
    ARKIME_SES_CMD_FUNC
} ArkimeSesCmd;
typedef void (*ArkimeCmd_func)(ArkimeSession_t *session, gpointer uw1, gpointer uw2);

void arkime_session_add_cmd(ArkimeSession_t *session, ArkimeSesCmd sesCmd, gpointer uw1, gpointer uw2, ArkimeCmd_func func);
void arkime_session_add_cmd_thread(int thread, gpointer uw1, gpointer uw2, ArkimeCmd_func func);

void arkime_session_set_stop_saving(ArkimeSession_t *session);
void arkime_session_set_stop_spi(ArkimeSession_t *session, int value);

/******************************************************************************/
/*
 * packet.c
 */

typedef ArkimePacketRC(*ArkimePacketEnqueue_cb)(ArkimePacketBatch_t *batch, ArkimePacket_t *const packet, const uint8_t *data, int len);
typedef ArkimePacketRC(*ArkimePacketEnqueue_cb2)(ArkimePacketBatch_t *batch, ArkimePacket_t *const packet, const uint8_t *data, int len, void *cbuw);

typedef int (*ArkimePacketSessionId_cb)(uint8_t *sessionId, ArkimePacket_t *const packet, const uint8_t *data, int len);

void     arkime_packet_init();
uint64_t arkime_packet_dropped_packets();
void     arkime_packet_exit();
void     arkime_packet_tcp_free(ArkimeSession_t *session);
int      arkime_packet_outstanding();
int      arkime_packet_frags_outstanding();
int      arkime_packet_frags_size();
uint64_t arkime_packet_dropped_frags();
uint64_t arkime_packet_dropped_overload();
uint64_t arkime_packet_total_bytes();
void     arkime_packet_perf_stats(GString *out, gboolean human);
uint64_t arkime_packet_written_bytes();
uint64_t arkime_packet_unwritten_bytes();
uint64_t arkime_packet_stats(int stat);
void     arkime_packet_thread_wake(int thread);
void     arkime_packet_flush();
void     arkime_packet_process_data(ArkimeSession_t *session, const uint8_t *data, int len, int which);
void     arkime_packet_add_packet_ip(char *ipstr, int mode);
void     arkime_packet_install_packet_ip();

void     arkime_packet_batch_init(ArkimePacketBatch_t *batch);
void     arkime_packet_batch_flush(ArkimePacketBatch_t *batch);
void     arkime_packet_batch(ArkimePacketBatch_t *batch, ArkimePacket_t *const packet);
void     arkime_packet_batch_process(ArkimePacketBatch_t *batch, ArkimePacket_t *const packet, int thread);
void     arkime_packet_batch_end_of_file(int readerPos);

int      arkime_packet_set_interface(int readerPos, int interfaceIndex, int dlt, int snaplen);
int      arkime_packet_interface_offsets_json(char *buf, int buflen, const ArkimeInterfaceInfo_t *interfaces, int count);
int      arkime_packet_dlt_to_index(int dlt);
int      arkime_packet_index_to_dlt(int dltIndex);
int      arkime_packet_dlt_index_count(void);
int      arkime_packet_dlt_index(const ArkimePacket_t *packet);
uint32_t arkime_packet_dlt_to_linktype(int dlt);
uint32_t arkime_packet_linktype_to_dlt(int linktype);
void     arkime_packet_drophash_add(ArkimeSession_t *session, int which, int min);
void     arkime_packet_flip_src_dst(ArkimeSession_t *session);

ArkimePacketRC arkime_packet_run_ethernet_cb(ArkimePacketBatch_t *batch, ArkimePacket_t *const packet, const uint8_t *data, int len, uint16_t type, const char *str);
/* For a parser registered on an ethertype that only wants some of its frames:
 * hands the rest back to the unknown ethertype handling, which a registered
 * callback otherwise bypasses. */
ArkimePacketRC arkime_packet_unknown_ether(ArkimePacketBatch_t *batch, ArkimePacket_t *const packet, const uint8_t *data, int len, uint16_t type, const char *str);
void     arkime_packet_set_ethernet_cb(uint16_t type, ArkimePacketEnqueue_cb enqueueCb);
void     arkime_packet_set_ethernet_cb2(uint16_t type, ArkimePacketEnqueue_cb2 enqueueCb, void *cbuw);

ArkimePacketRC arkime_packet_run_ip_cb(ArkimePacketBatch_t *batch, ArkimePacket_t *const packet, const uint8_t *data, int len, uint16_t type, const char *str);
gboolean arkime_packet_offsets_valid(const ArkimePacket_t *packet);
void     arkime_packet_set_ip_cb(uint16_t type, ArkimePacketEnqueue_cb enqueueCb);
void     arkime_packet_set_ip_cb2(uint16_t type, ArkimePacketEnqueue_cb2 enqueueCb, void *cbuw);

void     arkime_packet_set_udpport_enqueue_cb(uint16_t port, ArkimePacketEnqueue_cb enqueueCb);
void     arkime_packet_set_udpport_enqueue_cb2(uint16_t port, ArkimePacketEnqueue_cb2 enqueueCb, void *cbuw);
void     arkime_packet_set_udpport_type_enqueue_cb(uint16_t port, int type, ArkimePacketEnqueue_cb enqueueCb);
int      arkime_packet_frags_flush(gboolean all);

ArkimePacket_t *arkime_packet_alloc();
void arkime_packet_free(ArkimePacket_t *packet);

/******************************************************************************/
typedef void (*ArkimeProtocolCreateSessionId_cb)(uint8_t *sessionId, ArkimePacket_t *const packet);
typedef int (*ArkimeProtocolPreProcess_cb)(ArkimeSession_t *session, ArkimePacket_t *const packet, int isNewSession);
typedef int (*ArkimeProtocolProcess_cb)(ArkimeSession_t *session, ArkimePacket_t *const packet);
typedef void (*ArkimeProtocolSessionFree_cb)(ArkimeSession_t *session);
typedef void (*ArkimeProtocolSessionMidSave_cb)(ArkimeSession_t *session);

typedef struct {
    const char                       *name;
    uint32_t                          flags;
    ArkimeProtocolCreateSessionId_cb  createSessionId;
    ArkimeProtocolPreProcess_cb       preProcess;
    ArkimeProtocolProcess_cb          process;
    ArkimeProtocolSessionFree_cb      sFree;
    ArkimeProtocolSessionMidSave_cb   midSave;
    int                               sessionTimeout;
    int                               saveTimeout;
    int                               closingTimeout;
    uint32_t                          maxPackets;
    uint32_t                          maxStreams;
} ArkimeProtocol_t;

#define ARKIME_MPROTOCOL_MIN 1
#define ARKIME_MPROTOCOL_MAX 256

// Sessions have a normal ip community id
#define ARKIME_MPROTOCOL_FLAG_COMMUNITYID      0x01
// Sessions have an icmp style community id
#define ARKIME_MPROTOCOL_FLAG_COMMUNITYID_ICMP 0x02
// Expect a lot of sessions, 1.25x the maxStreams setting
#define ARKIME_MPROTOCOL_FLAG_STREAMS_HIGH     0x04
// Expect very few sessions, maxStreams/256, which is also the default
#define ARKIME_MPROTOCOL_FLAG_STREAMS_LOW      0x08
// Expect a moderate number of sessions, maxStreams/16
#define ARKIME_MPROTOCOL_FLAG_STREAMS_MED      0x10

// A save timeout of 0 means never mid save because of time, which is the
// default for everything except tcp
#define ARKIME_DEFAULT_SAVE_TIMEOUT    0
#define ARKIME_DEFAULT_CLOSING_TIMEOUT 5

int arkime_mprotocol_register_internal(const char                      *name,
                                       uint32_t                         flags,
                                       ArkimeProtocolCreateSessionId_cb createSessionId,
                                       ArkimeProtocolPreProcess_cb      preProcess,
                                       ArkimeProtocolProcess_cb         process,
                                       ArkimeProtocolSessionFree_cb     sFree,
                                       ArkimeProtocolSessionMidSave_cb  midSave,
                                       int                              sessionTimeout,
                                       size_t                           sessionsize,
                                       int                              apiversion);

#define arkime_mprotocol_register(name, flags, createSessionId, preProcess, process, sFree, midSave, sessionTimeout) arkime_mprotocol_register_internal(name, flags, createSessionId, preProcess, process, sFree, midSave, sessionTimeout, sizeof(ArkimeSession_t), ARKIME_API_VERSION)

int arkime_mprotocol_get(const char *name);

// The mProtocols common enough to be worth not looking up by name. These stay 0
// until the parser registers, and forever if it never loads. mProtocol 0 is
// never assigned to a session, so counts and timeouts for it are always empty.
extern int mProtocolTcp;
extern int mProtocolUdp;
extern int mProtocolIcmp;
extern int mProtocolIcmpv6;
extern int mProtocolSctp;
extern int mProtocolEsp;

void arkime_mprotocol_set_timeouts(int mProtocol, int saveTimeout, int closingTimeout);

void arkime_mprotocol_init();

void arkime_mprotocol_config();


/******************************************************************************/
/*
 * plugins.c
 */
typedef void (* ArkimePluginInitFunc)();
typedef void (* ArkimePluginIpFunc)(ArkimeSession_t *session, struct ip *packet, int len);
typedef void (* ArkimePluginUdpFunc)(ArkimeSession_t *session, const uint8_t *data, int len, int which);
typedef void (* ArkimePluginTcpFunc)(ArkimeSession_t *session, const uint8_t *data, int len, int which);
typedef void (* ArkimePluginSaveFunc)(ArkimeSession_t *session, int final);
typedef void (* ArkimePluginNewFunc)(ArkimeSession_t *session);
typedef void (* ArkimePluginExitFunc)();
typedef void (* ArkimePluginReloadFunc)();

typedef void (* ArkimePluginHttpDataFunc)(ArkimeSession_t *session, http_parser *hp, const char *at, size_t length);
typedef void (* ArkimePluginHttpFunc)(ArkimeSession_t *session, http_parser *hp);

typedef void (* ArkimePluginSMTPHeaderFunc)(ArkimeSession_t *session, const char *field, size_t field_len, const char *value, size_t value_len);
typedef void (* ArkimePluginSMTPFunc)(ArkimeSession_t *session);
typedef uint32_t (* ArkimePluginOutstandingFunc)();

#define ARKIME_PLUGIN_SAVE         0x00000001
#define ARKIME_PLUGIN_UDP          0x00000004
#define ARKIME_PLUGIN_TCP          0x00000008
#define ARKIME_PLUGIN_EXIT         0x00000010
#define ARKIME_PLUGIN_NEW          0x00000020
#define ARKIME_PLUGIN_RELOAD       0x00000040
#define ARKIME_PLUGIN_PRE_SAVE     0x00000100

#define ARKIME_PLUGIN_HP_OMB       0x00001000
#define ARKIME_PLUGIN_HP_OU        0x00002000
#define ARKIME_PLUGIN_HP_OHF       0x00004000
#define ARKIME_PLUGIN_HP_OHV       0x00008000
#define ARKIME_PLUGIN_HP_OHC       0x00010000
#define ARKIME_PLUGIN_HP_OB        0x00020000
#define ARKIME_PLUGIN_HP_OMC       0x00040000
#define ARKIME_PLUGIN_HP_OHFR      0x00080000

#define ARKIME_PLUGIN_SMTP_OH      0x00100000
#define ARKIME_PLUGIN_SMTP_OHC     0x00200000

void arkime_plugins_init();
void arkime_plugins_load(char **pluginsList, gboolean loadParsers);
void arkime_plugins_reload();

int  arkime_plugins_register_internal(const char *name, gboolean storeData, size_t sessionsize, int apiversion);
#define arkime_plugins_register(name, storeData) arkime_plugins_register_internal(name, storeData, sizeof(ArkimeSession_t), ARKIME_API_VERSION)

void arkime_plugins_set_cb(const char             *name,
                           ArkimePluginIpFunc      ipFunc,
                           ArkimePluginUdpFunc     udpFunc,
                           ArkimePluginTcpFunc     tcpFunc,
                           ArkimePluginSaveFunc    preSaveFunc,
                           ArkimePluginSaveFunc    saveFunc,
                           ArkimePluginNewFunc     newFunc,
                           ArkimePluginExitFunc    exitFunc,
                           ArkimePluginReloadFunc  reloadFunc);

void arkime_plugins_set_http_cb(const char              *name,
                                ArkimePluginHttpFunc     on_message_begin,
                                ArkimePluginHttpDataFunc on_url,
                                ArkimePluginHttpDataFunc on_header_field,
                                ArkimePluginHttpDataFunc on_header_value,
                                ArkimePluginHttpFunc     on_headers_complete,
                                ArkimePluginHttpDataFunc on_body,
                                ArkimePluginHttpFunc     on_message_complete);

void arkime_plugins_set_http_ext_cb(const char              *name,
                                    ArkimePluginHttpFunc     on_message_begin,
                                    ArkimePluginHttpDataFunc on_url,
                                    ArkimePluginHttpDataFunc on_header_field,
                                    ArkimePluginHttpDataFunc on_header_field_raw,
                                    ArkimePluginHttpDataFunc on_header_value,
                                    ArkimePluginHttpFunc     on_headers_complete,
                                    ArkimePluginHttpDataFunc on_body,
                                    ArkimePluginHttpFunc     on_message_complete);

void arkime_plugins_set_smtp_cb(const char                 *name,
                                ArkimePluginSMTPHeaderFunc  on_header,
                                ArkimePluginSMTPFunc        on_header_complete);

void arkime_plugins_set_outstanding_cb(const char                 *name,
                                       ArkimePluginOutstandingFunc outstandingFunc);

void arkime_plugins_cb_pre_save(ArkimeSession_t *session, int final);
void arkime_plugins_cb_save(ArkimeSession_t *session, int final);
void arkime_plugins_cb_new(ArkimeSession_t *session);
//void arkime_plugins_cb_ip(ArkimeSession_t *session, struct ip *packet, int len);
void arkime_plugins_cb_udp(ArkimeSession_t *session, const uint8_t *data, int len, int which);
void arkime_plugins_cb_tcp(ArkimeSession_t *session, const uint8_t *data, int len, int which);

void arkime_plugins_cb_hp_omb(ArkimeSession_t *session, http_parser *parser);
void arkime_plugins_cb_hp_ou(ArkimeSession_t *session, http_parser *parser, const char *at, size_t length);
void arkime_plugins_cb_hp_ohf(ArkimeSession_t *session, http_parser *parser, const char *at, size_t length);
void arkime_plugins_cb_hp_ohfr(ArkimeSession_t *session, http_parser *parser, const char *at, size_t length);
void arkime_plugins_cb_hp_ohv(ArkimeSession_t *session, http_parser *parser, const char *at, size_t length);
void arkime_plugins_cb_hp_ohc(ArkimeSession_t *session, http_parser *parser);
void arkime_plugins_cb_hp_ob(ArkimeSession_t *session, http_parser *parser, const char *at, size_t length);
void arkime_plugins_cb_hp_omc(ArkimeSession_t *session, http_parser *parser);

void arkime_plugins_cb_smtp_oh(ArkimeSession_t *session, const char *field, size_t field_len, const char *value, size_t value_len);
void arkime_plugins_cb_smtp_ohc(ArkimeSession_t *session);

void arkime_plugins_exit();

/******************************************************************************/
/*
 * yara.c
 */
void  arkime_yara_init();
void  arkime_yara_execute(ArkimeSession_t *session, const uint8_t *data, int len, int which);
void  arkime_yara_exit();
char *arkime_yara_version();

/******************************************************************************/
/*
 * field.c
 */

void arkime_field_init();
void arkime_field_define_json(const uint8_t *expression, int expression_len, const uint8_t *data, int data_len);
int  arkime_field_define_text(const char *text, int *shortcut);
int  arkime_field_define_text_full(const char *field, const char *text, int *shortcut);
int  arkime_field_define(const char *group, const char *kind, const char *expression, const char *friendlyName, const char *dbField, const char *help, ArkimeFieldType type, int flags, ...);

int  arkime_field_by_db(const char *dbField);
int  arkime_field_by_exp(const char *exp);
int  arkime_field_by_exp_ignore_error(const char *exp);
void arkime_field_by_exp_add_special(const char *exp, int pos);
const char *arkime_field_string_add(int pos, ArkimeSession_t *session, const char *string, int len, gboolean copy);
gboolean arkime_field_string_add_upper(int pos, ArkimeSession_t *session, const char *string, int len);
gboolean arkime_field_string_add_lower(int pos, ArkimeSession_t *session, const char *string, int len);
gboolean arkime_field_string_add_host(int pos, ArkimeSession_t *session, char *string, int len);
const char *arkime_field_string_uw_add(int pos, ArkimeSession_t *session, const char *string, int len, gpointer uw, gboolean copy);
gboolean arkime_field_int_add(int pos, ArkimeSession_t *session, int i);
gboolean arkime_field_int_sum(int pos, ArkimeSession_t *session, uint64_t i);
gboolean arkime_field_ip4_add(int pos, ArkimeSession_t *session, uint32_t i);
gboolean arkime_field_ip6_add(int pos, ArkimeSession_t *session, const uint8_t *val);
gboolean arkime_field_ip_add_str(int pos, ArkimeSession_t *session, const char *str);
gboolean arkime_field_float_add(int pos, ArkimeSession_t *session, float f);
void arkime_field_macoui_add(ArkimeSession_t *session, int macField, int ouiField, const uint8_t *mac);
gboolean arkime_field_mac_has(int pos, ArkimeSession_t *session, const uint8_t *mac);
gboolean arkime_field_ip_has(int pos, ArkimeSession_t *session, const struct in6_addr *ip);

int  arkime_field_count(int pos, ArkimeSession_t *session);
void arkime_field_swap(int pos1, int pos2, ArkimeSession_t *session);
void arkime_field_certsinfo_update_extra(void *cert, char *key, char *value);
GPtrArray *arkime_field_certsinfo_get_extra(const ArkimeSession_t *session, const char *key);
GPtrArray *arkime_field_certsinfo_get_extra_client(const ArkimeSession_t *session, const char *key);
void arkime_field_free(ArkimeSession_t *session);
void arkime_field_free_one(ArkimeSession_t *session, int pos);
void arkime_field_exit();

int arkime_field_by_exp_add_internal(const char *exp, ArkimeFieldType type, ArkimeFieldGetFunc getCb, ArkimeFieldSetFunc setCb);
void arkime_field_internal_sets_rules(int pos);

void arkime_field_ops_init(ArkimeFieldOps_t *ops, int numOps, uint16_t flags);
void arkime_field_ops_free(ArkimeFieldOps_t *ops);
char *arkime_field_ops_parse(ArkimeFieldOps_t *ops, uint16_t flags, gchar **strs);
void arkime_field_ops_add(ArkimeFieldOps_t *ops, int fieldPos, char *value, int valuelen);
void arkime_field_ops_add_match(ArkimeFieldOps_t *ops, int fieldPos, char *value, int valuelen, int matchPos);
void arkime_field_ops_run(ArkimeSession_t *session, ArkimeFieldOps_t *ops);
void arkime_field_ops_run_match(ArkimeSession_t *session, ArkimeFieldOps_t *ops, int matchPos);
void arkime_field_ops_run_match_claimed(ArkimeSession_t *session, ArkimeFieldOps_t *ops, int matchPos);

void *arkime_field_parse_ip(const char *str);
gboolean arkime_field_ip_equal(gconstpointer v1, gconstpointer v2);
guint arkime_field_ip_hash(gconstpointer v);

int arkime_field_object_register(const char *name, const char *help, ArkimeFieldObjectSaveFunc save, ArkimeFieldObjectFreeFunc free, ArkimeFieldObjectHashFunc hash, ArkimeFieldObjectCmpFunc cmp);
gboolean arkime_field_object_add(int pos, ArkimeSession_t *session, ArkimeFieldObject_t *object, int len);

/******************************************************************************/
/*
 * writers.c
 */

typedef void (*ArkimeWriterInit)(const char *name);
typedef uint32_t (*ArkimeWriterQueueLength)();
typedef void (*ArkimeWriterWrite)(const ArkimeSession_t *const session, ArkimePacket_t *const packet);
typedef void (*ArkimeWriterExit)();
typedef void (*ArkimeWriterIndex)(ArkimeSession_t *session);

extern ArkimeWriterQueueLength arkime_writer_queue_length;
extern ArkimeWriterWrite arkime_writer_write;
extern ArkimeWriterExit arkime_writer_exit;
extern ArkimeWriterIndex arkime_writer_index;


void arkime_writers_init();
void arkime_writers_start(char *name);
void arkime_writers_add(char *name, ArkimeWriterInit func);

/******************************************************************************/
/*
 * readers.c
 */

typedef struct {
    uint64_t total;
    uint64_t dropped;
} ArkimeReaderStats_t;

typedef struct {
    GRegex    *regex;
    int        field;
    char      *expand;
} ArkimeFilenameOps_t;

typedef void (*ArkimeReaderInit)(const char *name);
typedef int (*ArkimeReaderStats)(ArkimeReaderStats_t *stats);
typedef void (*ArkimeReaderStart)();
typedef void (*ArkimeReaderStop)();
typedef void (*ArkimeReaderExit)();

extern ArkimeReaderStart arkime_reader_start;
extern ArkimeReaderStats arkime_reader_stats;
extern ArkimeReaderStop  arkime_reader_stop;
extern ArkimeReaderExit  arkime_reader_exit;

void arkime_readers_init();
void arkime_readers_set(char *name);
struct bpf_program;
void arkime_readers_compile_bpf(const char *name, int dlt, int snaplen, const char *filter, struct bpf_program *bpf);
void arkime_readers_start();
void arkime_readers_add(char *name, ArkimeReaderInit func);
void arkime_readers_exit();
gboolean arkime_readers_is_dir(const char *path, gboolean followLinks);
gboolean arkime_readers_skip_bad_file(const char *filename);
struct stat;
int  arkime_readers_open_nofollow(const char *path, struct stat *st);
void arkime_readers_delete(const char *path, const struct stat *opened);

/******************************************************************************/
/*
 * reader-scheme.c
 */

typedef enum {
    ARKIME_SCHEME_FLAG_NONE      = 0x0000,
    ARKIME_SCHEME_FLAG_DIRHINT   = 0x0001,
    ARKIME_SCHEME_FLAG_MONITOR   = 0x0002,
    ARKIME_SCHEME_FLAG_RECURSIVE = 0x0004,
    ARKIME_SCHEME_FLAG_SKIP      = 0x0008,
    ARKIME_SCHEME_FLAG_DELETE    = 0x0010,
    ARKIME_SCHEME_FLAG_SORTED    = 0x0020,
    ARKIME_SCHEME_FLAG_INDIR     = 0x0040, // found by a directory walk or monitor, don't follow links
    ARKIME_SCHEME_FLAG_FOLLOWLINKS = 0x0080
} ArkimeSchemeFlags;

typedef struct {
    int refs;
    ArkimeFieldOps_t ops;
    void            *notifyClientRef;  // Opaque CommandClientRef_t* for async completion notification
} ArkimeSchemeAction_t;

typedef int (*ArkimeSchemeLoad)(const char *uri, ArkimeSchemeFlags flags, ArkimeSchemeAction_t *actions);
typedef void (*ArkimeSchemeExit)();

void arkime_reader_scheme_register(char *name, ArkimeSchemeLoad load, ArkimeSchemeExit exit);
int arkime_reader_scheme_process(const char *uri, uint8_t *data, int len, const char *extraInfo, ArkimeSchemeAction_t *actions);
void arkime_reader_scheme_actions_ref(ArkimeSchemeAction_t *actions);
void arkime_reader_scheme_actions_deref(ArkimeSchemeAction_t *actions);
void arkime_reader_scheme_load(const char *uri, ArkimeSchemeFlags flags, ArkimeSchemeAction_t *actions);
gboolean arkime_reader_scheme_last_load_batched();
gboolean arkime_reader_scheme_s3_valid_bucket(const char *bucket);

/******************************************************************************/
/*
 * rules.c
 */
typedef enum {
    ARKIME_RULE_TYPE_EVERY_PACKET,
    ARKIME_RULE_TYPE_SESSION_SETUP,
    ARKIME_RULE_TYPE_AFTER_CLASSIFY,
    ARKIME_RULE_TYPE_FIELD_SET,
    ARKIME_RULE_TYPE_BEFORE_SAVE,
    ARKIME_RULE_TYPE_NUM

} ArkimeRuleType;

void arkime_rules_init();
void arkime_rules_recompile();
void arkime_rules_reload();
#define ARKIME_RULES_RUN_FIELD_SET(session, pos, value) do { if (config.fields[pos]->ruleEnabled) arkime_rules_run_field_set(session, pos, value); } while (0)
void arkime_rules_run_field_set(ArkimeSession_t *session, int pos, const gpointer value);
int arkime_rules_run_every_packet(ArkimePacket_t *packet);
void arkime_rules_session_create(ArkimeSession_t *session);
void arkime_rules_run_session_setup(ArkimeSession_t *session, ArkimePacket_t *packet);
void arkime_rules_run_after_classify(ArkimeSession_t *session);
void arkime_rules_run_before_save(ArkimeSession_t *session, int final);
void arkime_rules_stats();
void arkime_rules_exit();
const char *arkime_zeek_service_to_protocol(const char *service);
const char *arkime_zeek_service_from_protocol(const char *protocol, int ipProtocol);
struct bpf_program;
void arkime_rules_bpf_compile(const char *filename, const char *bpf, struct bpf_program **bpfp);
void arkime_rules_bpfp_free(gpointer data);

/******************************************************************************/
/*
 * rulesv2.c
 */
typedef struct arkime_rulesv2_node ArkimeRulesV2Node_t;
typedef struct arkime_rulesv2_prog ArkimeRulesV2Prog_t;

ArkimeRulesV2Node_t *arkime_rulesv2_parse(const char *expression, int ruleType, char **error);
void arkime_rulesv2_print(const ArkimeRulesV2Node_t *node, GString *out);
void arkime_rulesv2_free(ArkimeRulesV2Node_t *node);
ArkimeRulesV2Prog_t *arkime_rulesv2_compile(const char *filename, const char *ruleName, int ruleType, const char *expression);
gboolean arkime_rulesv2_compiles(int ruleType, const char *expression, char **error);
gboolean arkime_rulesv2_eval(const ArkimeRulesV2Prog_t *prog, ArkimeSession_t *session, ArkimePacket_t *packet);
gboolean arkime_rulesv2_eval_set(const ArkimeRulesV2Prog_t *prog, ArkimeSession_t *session, int field, const void *value);
void arkime_rulesv2_explain(const ArkimeRulesV2Prog_t *prog, ArkimeSession_t *session, ArkimePacket_t *packet,
                            int triggerField, const void *triggerValue, GString *out);
void arkime_rulesv2_recompile(ArkimeRulesV2Prog_t *prog, const char *filename);
void arkime_rulesv2_disassemble(const ArkimeRulesV2Prog_t *prog, GString *out);
void arkime_rulesv2_prog_free(ArkimeRulesV2Prog_t *prog);
int arkime_rulesv2_required(const ArkimeRulesV2Prog_t *prog, const int16_t **required);
void arkime_rulesv2_share_start();
void arkime_rulesv2_share_end();

typedef enum {
    ARKIME_RULESV2_TRIGGER_ANY,         // any new value
    ARKIME_RULESV2_TRIGGER_INT,
    ARKIME_RULESV2_TRIGGER_INT_RANGE,
    ARKIME_RULESV2_TRIGGER_FLOAT,
    ARKIME_RULESV2_TRIGGER_STR,
    ARKIME_RULESV2_TRIGGER_HEAD,
    ARKIME_RULESV2_TRIGGER_TAIL,
    ARKIME_RULESV2_TRIGGER_CONTAINS,
    ARKIME_RULESV2_TRIGGER_CIDR         // str is addr/bits
} ArkimeRulesV2TriggerKind;

// Which fieldSet values should evaluate an expression rule
typedef struct {
    ArkimeRulesV2TriggerKind  kind;
    int16_t                   field;
    union {
        struct {
            int64_t           imin;
            int64_t           imax;
        };
        float                 f;
        struct {
            char             *str;
            uint8_t           family;   // CIDR: 4 or 6
            uint8_t           nocase;   // CONTAINS from a regex, compared ignoring ascii case
        };
    };
} ArkimeRulesV2Trigger_t;
int arkime_rulesv2_early(const ArkimeRulesV2Prog_t *prog, const ArkimeRulesV2Trigger_t **early);

int arkime_rulesv2_triggers(const ArkimeRulesV2Prog_t *prog, const ArkimeRulesV2Trigger_t **triggers);
// Rules that aren't fieldSet can only be true when the session's ip.src, ip.dst, port.src or port.dst
// matches one of the guards. -1 when there aren't any, the rule always has to run.
int arkime_rulesv2_guards(const ArkimeRulesV2Prog_t *prog, const ArkimeRulesV2Trigger_t **guards);

// A value passed to or returned from a rules function
typedef union {
    int64_t                i;       // also the result of a boolean function
    double                 f;
    const char            *s;
    const struct in6_addr *ip;
} ArkimeRulesV2Value_t;

/* A function rule expressions can call, from any packet thread. Return FALSE
 * for no result, the condition using it is then false like a missing field.
 * A returned string must stay valid until the evaluation finishes, for example
 * session memory or arkime_free_later. */
typedef gboolean (*ArkimeRulesV2FuncCb)(ArkimeSession_t *session, const ArkimeRulesV2Value_t *args, int nargs, ArkimeRulesV2Value_t *result, gpointer uw);

// Same args always give the same result without using the session, calls with constant args run once at load with a NULL session
#define ARKIME_RULESV2_FUNC_PURE 0x0001

/* Register before rules load, normally from arkime_plugin_init. signature is
 * the return type, a colon, then up to 8 argument types, using i integer,
 * f float, s string, a ip, and b boolean for the return, e.g. "b:si". */
void arkime_rulesv2_register_function(const char *name, const char *signature, uint32_t flags, ArkimeRulesV2FuncCb cb, gpointer uw);

// Compile fields: rules, matchType is how a string value compares
#define ARKIME_RULESV2_FIELDS_EXACT     0
#define ARKIME_RULESV2_FIELDS_HEAD      1
#define ARKIME_RULESV2_FIELDS_TAIL      2
#define ARKIME_RULESV2_FIELDS_CONTAINS  3
typedef struct arkime_rulesv2_fields ArkimeRulesV2Fields_t;
ArkimeRulesV2Fields_t *arkime_rulesv2_fields_new();
void arkime_rulesv2_fields_add(ArkimeRulesV2Fields_t *fields, int pos, gboolean negated, int matchType, const char *key);
ArkimeRulesV2Prog_t *arkime_rulesv2_fields_compile(ArkimeRulesV2Fields_t *fields, const char *filename, const char *ruleName, int ruleType);

/******************************************************************************/
/*
 * pq.c
 */
typedef void (*ArkimePQ_cb)(ArkimeSession_t *session, gpointer uw);

struct ArkimePQ_t;
typedef struct ArkimePQ_t ArkimePQ_t;

ArkimePQ_t *arkime_pq_alloc(int timeout, ArkimePQ_cb cb);
void arkime_pq_upsert(ArkimePQ_t *pq, ArkimeSession_t *session, void *uw);
void arkime_pq_remove(ArkimePQ_t *pq, ArkimeSession_t *session);
void arkime_pq_run(int thread, int max);
void arkime_pq_free(ArkimeSession_t *session);
void arkime_pq_flush(int thread);
void arkime_pq_perf_stats(GString *out, gboolean human);

/******************************************************************************/
/*
 * python.c
 */
void arkime_python_init();
void arkime_python_session_free(ArkimeSession_t *session);
void arkime_python_exit();

/******************************************************************************/
/*
 * js0n.c
 */
int js0n(const uint8_t *js, unsigned int len, unsigned int *out, unsigned int olen);

/******************************************************************************/
// Idea from https://github.com/git/git/blob/master/banned.h
#define BANNED(func, func2) sorry_##func##_is_a_banned_function_use_##func2

#undef strcpy
#define strcpy(x,y) BANNED(strcpy, g_strlcpy)
#undef strcat
#define strcat(x,y) BANNED(strcat, g_strlcat)
#undef strncpy
#define strncpy(x,y,n) BANNED(strncpy, g_strlcpy)
#undef strncat
#define strncat(x,y,n) BANNED(strncat, g_strlcat)

#undef sprintf
#define sprintf(...) BANNED(sprintf, snprintf)
#undef vsprintf
#define vsprintf(...) BANNED(vsprintf, vsnprintf)

#undef gmtime
#define gmtime(t) BANNED(gmtime, gmtime_r)
#undef localtime
#define localtime(t) BANNED(localtime, localtime_r)
#undef ctime
#define ctime(t) BANNED(ctime, ctime_r)
//#undef ctime_r
//#define ctime_r(t, buf) BANNED(ctime_r)
#undef asctime
#define asctime(t) BANNED(asctime, none)
#undef asctime_r
#define asctime_r(t, buf) BANNED(asctime_r, none)

