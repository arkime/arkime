/* iis2bleed.c -- CVE-2026-145705, the http.sys range over-read on HTTP/2 and HTTP/3,
 * written from the write-up at https://iis2bleed.com/
 *
 * Only HTTP/2 and HTTP/3 are vulnerable, so the attack itself is only seen in cleartext
 * h2c or traffic decrypted before capture.  HTTP/1 isn't vulnerable but shows the probing.
 * capture/detections/samples/iis2bleed.py is the same detection for scripters.
 *
 *   iis2bleed.shortname         low     an 8.3 short name request (WEB~1.CON), which puts the
 *                                       file in the cache, once per session and name
 *   iis2bleed.config-shortname  medium  the short name of a .CON file, once per client and server an hour
 *   iis2bleed.open-ranges       medium  a request Range of two or more ranges, all open ended,
 *                                       bytes=<size>-, <N>- in the write-up
 *   iis2bleed.multipart-206     high    that request answered by a multipart 206 over HTTP/2
 *   iis2bleed.probe-then-206    high    a 206 over HTTP/2 to a client that got a short name 404
 *                                       from the same server in the last 10 minutes
 *   iis2bleed.inverted-range    high    a reply Content-Range, or one of a multipart reply's parts,
 *                                       whose end is below its start, the leak is bytes N-(N-2)/size
 *
 * Short name requests are only watched to servers in the $internal shortcut, set
 * iis2bleedAllDirections=true for every server.
 *
 * Copyright Andy Wick
 * SPDX-License-Identifier: Apache-2.0
 */
#include "arkime.h"

extern ArkimeConfig_t        config;

LOCAL int      shortnameRule;
LOCAL int      configRule;
LOCAL int      openRangesRule;
LOCAL int      multipartRule;
LOCAL int      probeRule;
LOCAL int      invertedRule;
LOCAL int      probedCounter;
LOCAL uint64_t lastProbe;      // packet time of the last short name 404 anywhere, skips the counter's lock until there is one
LOCAL int      pluginNum;
LOCAL gboolean allDirections;
LOCAL ArkimeNets_t *internalNets;

// The requests of a session waiting for their answer, only the ones that matter
#define IIS2BLEED_MAX_REQUESTS 16
typedef struct {
    uint32_t num;
    char     token[17];   // the longest short name, 6 characters, ~, 6 digits and a 3 character extension
    char     range[96];
    uint8_t  tokenLen;
    uint8_t  rangeLen;
    uint8_t  isConfig;
    uint8_t  openRanges;
} Iis2bleedRequest_t;

typedef struct {
    Iis2bleedRequest_t req[IIS2BLEED_MAX_REQUESTS];
    char               range[96];      // the Range of the request whose headers are being read, cut short
    uint8_t            rangeLen;
    int8_t             rangeOpen;      // its open ended ranges, counted over all of it
    uint8_t            multipart;      // the reply being read is multipart/byteranges
    uint8_t            cnt;
} Iis2bleed_t;

// The event arguments used
enum { REQUEST_URI_PATH = 2, REQUEST_VERSION = 4, REQUEST_NUM = 5 };
enum { RESPONSE_STATUSCODE = 0, RESPONSE_VERSION = 1, RESPONSE_NUM = 2 };
enum { HEADER_VALUE = 1, HEADER_PART = 2 };

/******************************************************************************/
LOCAL Iis2bleed_t *iis2bleed_state(ArkimeSession_t *session)
{
    if (!session->pluginData[pluginNum])
        session->pluginData[pluginNum] = ARKIME_TYPE_ALLOC0(Iis2bleed_t);
    return session->pluginData[pluginNum];
}
/******************************************************************************/
LOCAL gboolean iis2bleed_http2(const ArkimeEventArg_t *version)
{
    return version->len == 1 && (version->str[0] == '2' || version->str[0] == '3');
}
/******************************************************************************/
// The client and server, the key of the short name 404 counter
LOCAL int iis2bleed_pair(const ArkimeSession_t *session, char *key)
{
    memcpy(key, &session->addr1, sizeof(session->addr1));
    memcpy(key + sizeof(session->addr1), &session->addr2, sizeof(session->addr2));
    return sizeof(session->addr1) + sizeof(session->addr2);
}
/******************************************************************************/
// A path segment that is an 8.3 short name: 1-6 characters, ~, 1-6 digits, an optional 1-3 character extension
LOCAL gboolean iis2bleed_is_shortname(const char *s, int len, gboolean *isConfig)
{
    int i = 0;
    while (i < len && s[i] != '~' && s[i] != '.')
        i++;
    if (i < 1 || i > 6 || i == len || s[i] != '~')
        return FALSE;

    const int digits = ++i;
    while (i < len && g_ascii_isdigit(s[i]))
        i++;
    if (i == digits || i - digits > 6)
        return FALSE;

    *isConfig = FALSE;
    if (i == len)
        return TRUE;
    if (s[i] != '.' || len - i - 1 < 1 || len - i - 1 > 3 || memchr(s + i + 1, '.', len - i - 1))
        return FALSE;
    *isConfig = len - i - 1 == 3 && g_ascii_strncasecmp(s + i + 1, "con", 3) == 0;
    return TRUE;
}
/******************************************************************************/
// The first short name segment of a decoded path, its length or 0
LOCAL int iis2bleed_find_shortname(const char *path, int len, const char **token, gboolean *isConfig)
{
    if (!memchr(path, '~', len))
        return 0;

    const char *end = path + len;
    const char *s = path;
    while (s < end) {
        const char *e = s;
        while (e < end && *e != '/' && *e != '\\')
            e++;
        if (e - s <= (int)sizeof(((Iis2bleedRequest_t *)0)->token) && iis2bleed_is_shortname(s, e - s, isConfig)) {
            *token = s;
            return e - s;
        }
        s = e + 1;
    }
    return 0;
}
/******************************************************************************/
// How many byte ranges a Range header has when every one is open ended, 0 when one isn't, -1 when it isn't a byte range
LOCAL int iis2bleed_open_ranges(const char *value, int len)
{
    const char *end = value + len;
    while (value < end && g_ascii_isspace(*value))
        value++;
    if (end - value < 6 || g_ascii_strncasecmp(value, "bytes", 5) != 0)
        return -1;
    value += 5;
    while (value < end && g_ascii_isspace(*value))
        value++;
    if (value == end || *value != '=')
        return -1;
    value++;

    int open = 0, ranges = 0;
    while (value < end) {
        while (value < end && (*value == ' ' || *value == '\t' || *value == ','))
            value++;
        if (value == end)
            break;
        const char *start = value;
        while (value < end && g_ascii_isdigit(*value))
            value++;
        const gboolean hasStart = value > start;
        while (value < end && (*value == ' ' || *value == '\t'))
            value++;
        if (value == end || *value != '-')
            return -1;
        value++;
        while (value < end && (*value == ' ' || *value == '\t'))
            value++;
        const char *last = value;
        while (value < end && g_ascii_isdigit(*value))
            value++;
        ranges++;
        if (hasStart && value == last)
            open++;
        while (value < end && (*value == ' ' || *value == '\t'))
            value++;
        if (value < end && *value != ',')
            return -1;
    }
    return open == ranges ? open : 0;
}
/******************************************************************************/
LOCAL void iis2bleed_range_header(ArkimeSession_t *session, int UNUSED(event), const ArkimeEventArg_t *args, int UNUSED(nargs), void UNUSED(*uw))
{
    Iis2bleed_t *state = iis2bleed_state(session);
    // Counted over the whole value, only the evidence is cut short
    const int open = iis2bleed_open_ranges(args[HEADER_VALUE].str, args[HEADER_VALUE].len);
    state->rangeOpen = CLAMP(open, -1, 127);
    state->rangeLen = MIN(args[HEADER_VALUE].len, (int)sizeof(state->range));
    if (state->rangeLen > 0)
        memcpy(state->range, args[HEADER_VALUE].str, state->rangeLen);
}
/******************************************************************************/
LOCAL void iis2bleed_content_type(ArkimeSession_t *session, int UNUSED(event), const ArkimeEventArg_t *args, int UNUSED(nargs), void UNUSED(*uw))
{
    Iis2bleed_t *state = session->pluginData[pluginNum];
    if (state)
        state->multipart = args[HEADER_VALUE].len >= 20 && g_ascii_strncasecmp(args[HEADER_VALUE].str, "multipart/byteranges", 20) == 0;
}
/******************************************************************************/
LOCAL void iis2bleed_request(ArkimeSession_t *session, int UNUSED(event), const ArkimeEventArg_t *args, int UNUSED(nargs), void UNUSED(*uw))
{
    Iis2bleed_t *state = session->pluginData[pluginNum];
    const char  *range = state ? state->range : NULL;
    const int    rangeLen = state ? state->rangeLen : 0;
    const int    open = rangeLen ? state->rangeOpen : 0;
    if (state)
        state->rangeLen = 0;

    if (open >= 2) {
        ArkimeDetectionEvidence_t ev;
        arkime_detection_evidence_init(&ev);
        arkime_detection_evidence_str(&ev, "range", range, rangeLen);
        arkime_detection_evidence_str(&ev, "path", args[REQUEST_URI_PATH].str, MIN(args[REQUEST_URI_PATH].len, 512));
        arkime_detection_evidence_str(&ev, "version", args[REQUEST_VERSION].str, args[REQUEST_VERSION].len);

        char msg[100];
        const int len = snprintf(msg, sizeof(msg), "Range with %d open ended ranges over HTTP/%.*s", open, MIN(args[REQUEST_VERSION].len, 8), args[REQUEST_VERSION].str);
        arkime_detection_add(session, openRangesRule, msg, len, &ev, range, rangeLen);
    }

    const char *token = NULL;
    gboolean    isConfig = FALSE;
    int         tokenLen = iis2bleed_find_shortname(args[REQUEST_URI_PATH].str, args[REQUEST_URI_PATH].len, &token, &isConfig);
    if (tokenLen && !allDirections && !arkime_nets_has(internalNets, &session->addr2))
        tokenLen = 0;

    if (!tokenLen && open < 2)
        return;

    state = iis2bleed_state(session);
    if (state->cnt >= IIS2BLEED_MAX_REQUESTS)
        return;
    Iis2bleedRequest_t *req = &state->req[state->cnt++];
    memset(req, 0, sizeof(*req));
    req->num = args[REQUEST_NUM].num;
    req->tokenLen = tokenLen;
    if (tokenLen)
        memcpy(req->token, token, tokenLen);
    req->isConfig = isConfig;
    if (open >= 2) {
        req->openRanges = open;
        req->rangeLen = rangeLen;
        memcpy(req->range, range, rangeLen);
    }
}
/******************************************************************************/
// A short name request is raised once its answer is in, or when the session ends without one
LOCAL void iis2bleed_shortname(ArkimeSession_t *session, const Iis2bleedRequest_t *req, int status, const ArkimeEventArg_t *version)
{
    ArkimeDetectionEvidence_t ev;
    arkime_detection_evidence_init(&ev);
    arkime_detection_evidence_str(&ev, "shortname", req->token, req->tokenLen);
    if (status)
        arkime_detection_evidence_int(&ev, "status", status);
    if (version)
        arkime_detection_evidence_str(&ev, "version", version->str, version->len);

    char msg[100];
    int  len = snprintf(msg, sizeof(msg), "Request for the 8.3 short name %.*s", req->tokenLen, req->token);
    if (status)
        len += snprintf(msg + len, sizeof(msg) - len, ", answered %d", status);
    arkime_detection_add(session, shortnameRule, msg, len, &ev, req->token, req->tokenLen);

    if (req->isConfig) {
        len = snprintf(msg, sizeof(msg), "Request for the 8.3 short name %.*s of a .CON file", req->tokenLen, req->token);
        arkime_detection_add(session, configRule, msg, len, &ev, NULL, 0);
    }
}
/******************************************************************************/
LOCAL void iis2bleed_response(ArkimeSession_t *session, int UNUSED(event), const ArkimeEventArg_t *args, int UNUSED(nargs), void UNUSED(*uw))
{
    // A 206 checks the counter in any session, the probes may have come over another connection
    Iis2bleed_t *state = session->pluginData[pluginNum];
    const int status = args[RESPONSE_STATUSCODE].num;
    if (!state && (status != 206 || !iis2bleed_http2(&args[RESPONSE_VERSION])))
        return;

    const gboolean multipart = state && state->multipart;
    if (state)
        state->multipart = 0;
    if (status < 200)
        return;

    Iis2bleedRequest_t req;
    gboolean found = FALSE;
    for (int i = 0; state && i < state->cnt; i++) {
        if (state->req[i].num == (uint32_t)args[RESPONSE_NUM].num) {
            req = state->req[i];
            found = TRUE;
            state->cnt--;
            memmove(&state->req[i], &state->req[i + 1], (state->cnt - i) * sizeof(state->req[0]));
            break;
        }
    }

    char key[32];
    const int keyLen = iis2bleed_pair(session, key);

    if (found && req.tokenLen) {
        iis2bleed_shortname(session, &req, status, &args[RESPONSE_VERSION]);
        if (status == 404) {
            arkime_counter_add(probedCounter, session, key, keyLen, 1);
            __atomic_store_n(&lastProbe, (uint64_t)session->lastPacket.tv_sec, __ATOMIC_RELAXED);
        }
    }

    if (status != 206 || !iis2bleed_http2(&args[RESPONSE_VERSION]))
        return;

    ArkimeDetectionEvidence_t ev;
    arkime_detection_evidence_init(&ev);
    if (found && req.rangeLen)
        arkime_detection_evidence_str(&ev, "range", req.range, req.rangeLen);
    arkime_detection_evidence_str(&ev, "version", args[RESPONSE_VERSION].str, args[RESPONSE_VERSION].len);

    if (found && req.openRanges && multipart) {
        char msg[150];
        const int len = snprintf(msg, sizeof(msg), "Multipart 206 to the open ended ranges %.*s", req.rangeLen, req.range);
        arkime_detection_add(session, multipartRule, msg, len, &ev, NULL, 0);
    }

    const uint64_t probe = __atomic_load_n(&lastProbe, __ATOMIC_RELAXED);
    if (probe && (uint64_t)session->lastPacket.tv_sec <= probe + 600 && arkime_counter_add(probedCounter, session, key, keyLen, 0) > 0)
        arkime_detection_add(session, probeRule, "206 over HTTP/2 after a short name 404 from this server", -1, &ev, NULL, 0);
}
/******************************************************************************/
LOCAL const char *iis2bleed_number(const char *s, const char *end, uint64_t *value)
{
    while (s < end && (*s == ' ' || *s == '\t'))
        s++;
    const char *start = s;
    *value = 0;
    while (s < end && g_ascii_isdigit(*s) && s - start < 19)
        *value = *value * 10 + (*s++ - '0');
    return s > start ? s : NULL;
}
/******************************************************************************/
LOCAL void iis2bleed_content_range(ArkimeSession_t *session, int UNUSED(event), const ArkimeEventArg_t *args, int nargs, void UNUSED(*uw))
{
    const char *s = args[HEADER_VALUE].str;
    const char *end = s + args[HEADER_VALUE].len;

    while (s < end && (*s == ' ' || *s == '\t'))
        s++;
    if (end - s < 6 || g_ascii_strncasecmp(s, "bytes", 5) != 0 || !g_ascii_isspace(s[5]))
        return;

    uint64_t first, last;
    s = iis2bleed_number(s + 5, end, &first);
    while (s && s < end && (*s == ' ' || *s == '\t'))
        s++;
    if (!s || s == end || *s != '-')
        return;
    s = iis2bleed_number(s + 1, end, &last);
    if (!s || last >= first)
        return;

    int valueLen = MIN(args[HEADER_VALUE].len, 200);
    const char *value = args[HEADER_VALUE].str;
    while (valueLen && g_ascii_isspace(*value)) {
        value++;
        valueLen--;
    }

    ArkimeDetectionEvidence_t ev;
    arkime_detection_evidence_init(&ev);
    arkime_detection_evidence_str(&ev, "content_range", value, valueLen);
    arkime_detection_evidence_bool(&ev, "writeup_shape", last + 2 == first);
    if (nargs > HEADER_PART)
        arkime_detection_evidence_int(&ev, "part", args[HEADER_PART].num);

    char msg[300];
    const int len = snprintf(msg, sizeof(msg), "Reply Content-Range %.*s ends below its start", valueLen, value);
    arkime_detection_add(session, invertedRule, msg, len, &ev, value, valueLen);
}
/******************************************************************************/
LOCAL void iis2bleed_pre_save(ArkimeSession_t *session, int final)
{
    Iis2bleed_t *state = session->pluginData[pluginNum];
    if (!final || !state)
        return;
    for (int i = 0; i < state->cnt; i++) {
        if (state->req[i].tokenLen)
            iis2bleed_shortname(session, &state->req[i], 0, NULL);
    }
    ARKIME_TYPE_FREE(Iis2bleed_t, state);
    session->pluginData[pluginNum] = NULL;
}
/******************************************************************************/
void arkime_detection_init()
{
    const char *probe = "ruleset:iis2bleed;category:attempted-recon;cve:CVE-2026-145705;mitre:T1190;reference:https://iis2bleed.com/";
    const char *leak = "ruleset:iis2bleed;category:successful-recon-limited;cve:CVE-2026-145705;mitre:T1190;reference:https://iis2bleed.com/";
    char spec[500];

    snprintf(spec, sizeof(spec), "name:IIS 8.3 short name request;severity:low;scope:session;%s", probe);
    shortnameRule = arkime_detection_define("iis2bleed.shortname", spec);
    snprintf(spec, sizeof(spec), "name:IIS 8.3 short name request for a .CON file;severity:medium;scope:pair;suppress:3600;%s", probe);
    configRule = arkime_detection_define("iis2bleed.config-shortname", spec);
    snprintf(spec, sizeof(spec), "name:HTTP Range with several open ended ranges;severity:medium;scope:session;%s", probe);
    openRangesRule = arkime_detection_define("iis2bleed.open-ranges", spec);
    snprintf(spec, sizeof(spec), "name:IIS2Bleed multipart 206 to open ended ranges;severity:high;scope:session;%s", leak);
    multipartRule = arkime_detection_define("iis2bleed.multipart-206", spec);
    snprintf(spec, sizeof(spec), "name:IIS2Bleed 206 after a short name probe;severity:high;scope:pair;suppress:600;%s", leak);
    probeRule = arkime_detection_define("iis2bleed.probe-then-206", spec);
    snprintf(spec, sizeof(spec), "name:IIS2Bleed Content-Range with its end below its start;severity:high;scope:session;%s", leak);
    invertedRule = arkime_detection_define("iis2bleed.inverted-range", spec);

    probedCounter = arkime_counter_define("iis2bleed.probed", 600, 0);
    allDirections = arkime_config_boolean(NULL, "iis2bleedAllDirections", FALSE);

    internalNets = arkime_nets_get("$internal");

    pluginNum = arkime_plugins_register("iis2bleed", TRUE);
    arkime_plugins_set_cb("iis2bleed", NULL, NULL, NULL, iis2bleed_pre_save, NULL, NULL, NULL, NULL);

    const char *name[] = {"name"};
    const char *range[] = {"range"};
    const char *contentType[] = {"content-type"};
    const char *contentRange[] = {"content-range"};
    arkime_event_subscribe("http.request.header", 1, name, range, iis2bleed_range_header, NULL);
    arkime_event_subscribe("http.request", 0, NULL, NULL, iis2bleed_request, NULL);
    arkime_event_subscribe("http.response.header", 1, name, contentType, iis2bleed_content_type, NULL);
    arkime_event_subscribe("http.response", 0, NULL, NULL, iis2bleed_response, NULL);
    arkime_event_subscribe("http.response.header", 1, name, contentRange, iis2bleed_content_range, NULL);
    arkime_event_subscribe("http.response.part_header", 1, name, contentRange, iis2bleed_content_range, NULL);
}
