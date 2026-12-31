/* allevents.c -- Test detector that subscribes to every capture event
 *
 * Each event raises its own detection, test.event.<event name>, so a test can
 * check every event fires.  The detector defines each event with the spec the
 * parser uses, a different spec stops capture, and reads every argument so the
 * fuzzer and ASan see each length.  Fuzzing loads it, tests.pl turns it off
 * with disableDetections since it fires on every session.
 *
 * Copyright Andy Wick
 * SPDX-License-Identifier: Apache-2.0
 */
#include "arkime.h"

extern ArkimeConfig_t config;

typedef struct {
    const char *name;
    const char *spec;
    char       *argName[ARKIME_EVENT_MAX_ARGS];
    char        argType[ARKIME_EVENT_MAX_ARGS];
    int         nargs;
    int         rule;
} AllEvent_t;

LOCAL AllEvent_t allEvents[] = {
    {.name = "session.new", .spec = ""},
    {.name = "session.close", .spec = "state:s,databytes_src:i,databytes_dst:i,length:i"},
    {.name = "session.established", .spec = ""},
    {.name = "tcp.syn", .spec = "synack:i,window:i,options:b,ip_options:b"},
    {.name = "tls.client_hello", .spec = "host_http:s,ja4:s"},
    {.name = "tls.server_hello", .spec = "version:s,cipher:s"},
    {.name = "tls.certificate", .spec = "subject_cn:s,issuer_cn:s,notbefore:i,notafter:i,self_signed:i,ca:i,hash:s,der:b"},
    {.name = "tls.client_certificate", .spec = "subject_cn:s,issuer_cn:s,notbefore:i,notafter:i,self_signed:i,ca:i,hash:s,der:b"},
    {.name = "http.request", .spec = "method:s,target:s,uri_path:s,host_http:s,version:s,num:i"},
    {.name = "http.response", .spec = "statuscode:i,version:s,num:i,statusmsg:s"},
    {.name = "http.request.header", .spec = "name:s,value:s"},
    {.name = "http.response.header", .spec = "name:s,value:s"},
    {.name = "http.request.part_header", .spec = "name:s,value:s,part:i"},
    {.name = "http.response.part_header", .spec = "name:s,value:s,part:i"},
    {.name = "http.request.body", .spec = "data:b,offset:i,num:i"},
    {.name = "http.response.body", .spec = "data:b,offset:i,num:i"},
    {.name = "http.request.done", .spec = "bodylen_src:i,num:i,md5:s,sha256:s,bodymagic:s,filename:s"},
    {.name = "http.response.done", .spec = "statuscode:i,bodylen_dst:i,num:i,md5:s,sha256:s,bodymagic:s,filename:s"},
    {.name = "dns.query", .spec = "query_host:s,query_type:s,query_class:s,opcode:s"},
    {.name = "dns.answer", .spec = "answer_name:s,answer_type:s,value:s,answer_ttl:i"},
    {.name = "dns.response", .spec = "query_host:s,query_type:s,status:s,answers:i"},
};

// Subscribed before the events are defined and ahead of the unfiltered
// subscriptions, so the filter code runs too
LOCAL struct {
    const char *event;
    const char *arg;
    const char *value;
} allFilters[] = {
    {"http.request.header", "name", "host"},
    {"http.response.header", "name", "content-type"},
    {"http.response", "statuscode", "200"},
    {"dns.response", "answers", "0"},
};

#define ALL_EVIDENCE_MAX 200

LOCAL volatile uint32_t allSum;

/******************************************************************************/
LOCAL void allevents_cb(ArkimeSession_t *session, int UNUSED(event), const ArkimeEventArg_t *args, int nargs, void *uw)
{
    const AllEvent_t *e = uw;

    if (nargs != e->nargs) {
        LOG("ERROR - Event %s fired with %d arguments, expected %d", e->name, nargs, e->nargs);
        abort();
    }

    ArkimeDetectionEvidence_t ev;
    arkime_detection_evidence_init(&ev);

    for (int a = 0; a < nargs; a++) {
        const ArkimeEventArg_t *arg = &args[a];
        if (arg->type != e->argType[a] || (arg->type != 'i' && (arg->len < 0 || (arg->len > 0 && !arg->str)))) {
            LOG("ERROR - Event %s argument %s is type %c len %d, expected type %c", e->name, e->argName[a], arg->type, arg->len, e->argType[a]);
            abort();
        }

        if (arg->type == 'i') {
            arkime_detection_evidence_int(&ev, e->argName[a], arg->num);
            continue;
        }

        // Read every byte, so a length past the data is an ASan error
        for (int i = 0; i < arg->len; i++)
            allSum += (uint8_t)arg->str[i];

        if (arg->type == 's') {
            arkime_detection_evidence_str(&ev, e->argName[a], arg->str, MIN(arg->len, ALL_EVIDENCE_MAX));
        } else {
            char hex[ALL_EVIDENCE_MAX + 1];
            const int n = MIN(arg->len, ALL_EVIDENCE_MAX / 2);
            for (int i = 0; i < n; i++)
                snprintf(hex + i * 2, 3, "%02x", (uint8_t)arg->str[i]);
            arkime_detection_evidence_str(&ev, e->argName[a], hex, n * 2);
        }
    }

    if (!session)
        return;

    char msg[100];
    const int msgLen = snprintf(msg, sizeof(msg), "Event %s fired", e->name);
    arkime_detection_add(session, e->rule, msg, msgLen, &ev, NULL, 0);
}
/******************************************************************************/
void arkime_detection_init()
{
    for (guint f = 0; f < G_N_ELEMENTS(allFilters); f++) {
        for (guint i = 0; i < G_N_ELEMENTS(allEvents); i++) {
            if (strcmp(allEvents[i].name, allFilters[f].event) == 0)
                arkime_event_subscribe(allFilters[f].event, 1, &allFilters[f].arg, &allFilters[f].value, allevents_cb, &allEvents[i]);
        }
    }

    for (guint i = 0; i < G_N_ELEMENTS(allEvents); i++) {
        AllEvent_t *e = &allEvents[i];

        char **parts = g_strsplit(e->spec, ",", 0);
        for (int p = 0; parts[p] && e->nargs < ARKIME_EVENT_MAX_ARGS; p++) {
            const char *colon = strchr(parts[p], ':');
            e->argType[e->nargs] = colon[1];
            e->argName[e->nargs] = g_strndup(parts[p], colon - parts[p]);
            e->nargs++;
        }
        g_strfreev(parts);

        char id[100], spec[200];
        snprintf(id, sizeof(id), "test.event.%s", e->name);
        snprintf(spec, sizeof(spec), "name:Event %s;severity:info;scope:session;ruleset:test-events;category:test", e->name);
        e->rule = arkime_detection_define(id, spec);

        arkime_event_define(e->name, e->spec);
        arkime_event_subscribe(e->name, 0, NULL, NULL, allevents_cb, e);
    }
}
