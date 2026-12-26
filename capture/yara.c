/******************************************************************************/
/* yara.c  -- Functions dealing with yara library
 *
 * Copyright 2012-2017 AOL Inc. All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 */
#include "arkime.h"
#include "yara.h"

#if !defined(YR_MAJOR_VERSION) || YR_MAJOR_VERSION < 4
#error "Yara 4.0 or later is required"
#endif

extern ArkimeConfig_t config;

/******************************************************************************/
char *arkime_yara_version()
{
    static char buf[100];
    snprintf(buf, sizeof(buf), "%d.%d.%d", YR_MAJOR_VERSION, YR_MINOR_VERSION, YR_MICRO_VERSION);
    return buf;
}

/******************************************************************************/
// The compiled rules and their detection rules, swapped together on a reload
typedef struct {
    YR_COMPILER *compiler;
    YR_RULES    *rules;
    GHashTable  *detections;  // YR_RULE * -> detection rule + 1
} ArkimeYara_t;

typedef struct {
    ArkimeSession_t    *session;
    const ArkimeYara_t *yara;
    int                 which;
} ArkimeYaraScan_t;

LOCAL  ArkimeYara_t *yara;
LOCAL  int           yFlags = 0;
LOCAL  gboolean      yaraDetections;

/******************************************************************************/
LOCAL void arkime_yara_report_error(int error_level, const char *file_name, int line_number, const YR_RULE *UNUSED(rule), const char *error_message, void *UNUSED(user_data))
{
    LOG("%d %s:%d: %s\n", error_level, file_name, line_number, error_message);
}
/******************************************************************************/
LOCAL void arkime_yara_open(const char *filename, YR_COMPILER **compiler, YR_RULES **rules)
{
    yr_compiler_create(compiler);
    (*compiler)->callback = arkime_yara_report_error;

    if (filename) {
        FILE *rule_file;

        rule_file = fopen(filename, "r");

        if (rule_file != NULL) {
            int errors = yr_compiler_add_file(*compiler, rule_file, NULL, filename);

            fclose(rule_file);

            if (errors) {
                CONFIGEXIT("yara could not compile rules file: %s", filename);
            }
            yr_compiler_get_rules(*compiler, rules);
        } else {
            CONFIGEXIT("yara could not open file: %s", filename);
        }
    }
}
/******************************************************************************/
LOCAL void arkime_yara_free(void *data)
{
    ArkimeYara_t *y = data;
    yr_rules_destroy(y->rules);
    yr_compiler_destroy(y->compiler);
    if (y->detections)
        g_hash_table_destroy(y->detections);
    g_free(y);
}
/******************************************************************************/
// A spec value can't have the ; that separates options
LOCAL void arkime_yara_spec_add(GString *spec, const char *key, const char *value)
{
    if (!value || !*value)
        return;
    char *v = g_strndup(value, 500);
    g_strdelimit(v, ";", ',');
    g_string_append_printf(spec, ";%s:%s", key, v);
    g_free(v);
}
/******************************************************************************/
/* Each rule is a detection rule, its meta gives the options: description, severity
 * (or a 0-100 score), category, reference, cve, mitre, sid and rev */
LOCAL int arkime_yara_define(const YR_RULE *rule)
{
    const char *description = NULL;
    const char *severity = NULL;
    const char *category = NULL;
    const char *reference = NULL;
    const char *cve = NULL;
    const char *mitre = NULL;
    int64_t     score = -1;
    int64_t     sid = 0;
    int64_t     rev = 0;

    const YR_META *meta;
    yr_rule_metas_foreach(rule, meta) {
        const char *k = meta->identifier;
        if (meta->type == META_TYPE_STRING) {
            if (strcmp(k, "description") == 0)
                description = meta->string;
            else if (strcmp(k, "severity") == 0)
                severity = meta->string;
            else if (strcmp(k, "category") == 0)
                category = meta->string;
            else if (strcmp(k, "reference") == 0)
                reference = meta->string;
            else if (strcmp(k, "cve") == 0)
                cve = meta->string;
            else if (strcmp(k, "mitre") == 0)
                mitre = meta->string;
        } else if (meta->type == META_TYPE_INTEGER) {
            // A number for severity is a score in public rule sets
            if (strcmp(k, "score") == 0 || (strcmp(k, "severity") == 0 && score < 0))
                score = meta->integer;
            else if (strcmp(k, "sid") == 0)
                sid = meta->integer;
            else if (strcmp(k, "rev") == 0)
                rev = meta->integer;
        }
    }

    // Any case, critical is high, anything else uses the score
    static const char *severities[] = {"high", "medium", "low", "info"};
    const char *known = NULL;
    for (int i = 0; severity && i < (int)ARRAY_LEN(severities); i++) {
        if (g_ascii_strcasecmp(severity, severities[i]) == 0)
            known = severities[i];
    }
    if (severity && g_ascii_strcasecmp(severity, "critical") == 0)
        known = "high";
    severity = known;

    if (!severity) {
        if (score >= 80)
            severity = "high";
        else if (score >= 60)
            severity = "medium";
        else if (score >= 0 && score < 40)
            severity = "info";
        else
            severity = "low";
    }

    if (!category) {
        const char *tag;
        yr_rule_tags_foreach(rule, tag) {
            category = tag;
            break;
        }
    }

    char id[300];
    if (strcmp(rule->ns->name, "default") == 0)
        snprintf(id, sizeof(id), "yara.%s", rule->identifier);
    else
        snprintf(id, sizeof(id), "yara.%s.%s", rule->ns->name, rule->identifier);

    GString *spec = g_string_new("ruleset:yara");
    arkime_yara_spec_add(spec, "name", description ? description : rule->identifier);
    arkime_yara_spec_add(spec, "severity", severity);
    arkime_yara_spec_add(spec, "category", category);
    arkime_yara_spec_add(spec, "reference", reference);
    arkime_yara_spec_add(spec, "cve", cve);
    arkime_yara_spec_add(spec, "mitre", mitre);
    if (sid > 0 && sid <= UINT32_MAX)
        g_string_append_printf(spec, ";sid:%" PRId64, sid);
    if (rev > 0 && rev <= UINT32_MAX)
        g_string_append_printf(spec, ";rev:%" PRId64, rev);

    const ArkimeDetectionSource_t src = {config.yara, NULL, NULL, NULL, NULL};
    const int r = arkime_detection_define_rules(id, spec->str, &src);
    g_string_free(spec, TRUE);
    return r;
}
/******************************************************************************/
LOCAL void arkime_yara_load(const char *name)
{
    if (!name)
        return;

    ArkimeYara_t *y = g_new0(ArkimeYara_t, 1);
    arkime_yara_open(name, &y->compiler, &y->rules);

    if (yaraDetections) {
        y->detections = g_hash_table_new(g_direct_hash, g_direct_equal);
        const YR_RULE *rule;
        yr_rules_foreach(y->rules, rule) {
            // Private rules are only used by other rules, they never match on their own
            if (RULE_IS_PRIVATE(rule))
                continue;
            const int r = arkime_yara_define(rule);
            if (r >= 0)
                g_hash_table_insert(y->detections, (gpointer)rule, GINT_TO_POINTER(r + 1));
        }
    }

    ArkimeYara_t *old = yara;
    ARKIME_THREAD_ATOMIC_STORE(yara, y);
    if (old)
        arkime_free_later(old, arkime_yara_free);
}
/******************************************************************************/
void arkime_yara_init()
{
    if (arkime_config_boolean(NULL, "yaraFastMode", TRUE))
        yFlags |= SCAN_FLAGS_FAST_MODE;

    yaraDetections = arkime_config_boolean(NULL, "yaraDetections", TRUE);

    yr_initialize();

    if (config.yara)
        arkime_config_monitor_file("yara file", config.yara, arkime_yara_load);
}

/******************************************************************************/
// The matched strings are the evidence, each one's first match
LOCAL void arkime_yara_detection(YR_SCAN_CONTEXT *context, YR_RULE *rule, const ArkimeYaraScan_t *scan, int r)
{
    // Tuning can turn a YARA rule's detection off, the match still tags the session
    if (arkime_detection_rule_disabled(r))
        return;

#define ARKIME_YARA_MAX_EVIDENCE 10
    const char *names[ARKIME_YARA_MAX_EVIDENCE];
    int         nameLens[ARKIME_YARA_MAX_EVIDENCE];
    int64_t     offsets[ARKIME_YARA_MAX_EVIDENCE];
    const char *datas[ARKIME_YARA_MAX_EVIDENCE];
    int         dataLens[ARKIME_YARA_MAX_EVIDENCE];
    int         n = 0;

    const YR_STRING *string;
    yr_rule_strings_foreach(rule, string) {
        const YR_MATCH *match;
        yr_string_matches_foreach(context, string, match) {
            if (n < ARKIME_YARA_MAX_EVIDENCE) {
                names[n] = string->identifier;
                nameLens[n] = strlen(string->identifier);
                offsets[n] = match->offset;
                datas[n] = (const char *)match->data;
                dataLens[n] = MIN(match->data_length, 64);
                n++;
            }
            break;
        }
    }

    ArkimeDetectionEvidence_t ev;
    arkime_detection_evidence_init(&ev);
    arkime_detection_evidence_str(&ev, "direction", scan->which ? "to_client" : "to_server", -1);
    if (n) {
        arkime_detection_evidence_str_array(&ev, "strings", names, nameLens, n);
        arkime_detection_evidence_int_array(&ev, "offsets", offsets, n);
        arkime_detection_evidence_str_array(&ev, "data", datas, dataLens, n);
    }

    char msg[300];
    const int msgLen = snprintf(msg, sizeof(msg), "YARA rule %s matched", rule->identifier);
    arkime_detection_add(scan->session, r, msg, MIN(msgLen, (int)sizeof(msg) - 1), &ev, NULL, 0);
}
/******************************************************************************/
LOCAL int arkime_yara_callback(YR_SCAN_CONTEXT *context, int message, YR_RULE *rule, ArkimeYaraScan_t *scan)
{
    if (message != CALLBACK_MSG_RULE_MATCHING)
        return CALLBACK_CONTINUE;

    char tagname[256];
    const char *tag;

    snprintf(tagname, sizeof(tagname), "yara:%s", rule->identifier);
    arkime_session_add_tag(scan->session, tagname);
    tag = rule->tags;
    while (tag != NULL && *tag) {
        snprintf(tagname, sizeof(tagname), "yara:%s", tag);
        arkime_session_add_tag(scan->session, tagname);
        tag += strlen(tag) + 1;
    }

    if (scan->yara->detections) {
        const int r = GPOINTER_TO_INT(g_hash_table_lookup(scan->yara->detections, rule)) - 1;
        if (r >= 0)
            arkime_yara_detection(context, rule, scan, r);
    }

    return CALLBACK_CONTINUE;
}
/******************************************************************************/
void arkime_yara_execute(ArkimeSession_t *session, const uint8_t *data, int len, int which)
{
    const ArkimeYaraScan_t scan = {session, ARKIME_THREAD_ATOMIC_LOAD(yara), which};
    if (!scan.yara)
        return;
    yr_rules_scan_mem(scan.yara->rules, (uint8_t *)data, len, yFlags, (YR_CALLBACK_FUNC)arkime_yara_callback, (void *)&scan, 0);
}
/******************************************************************************/
void arkime_yara_exit()
{
    if (yara)
        arkime_yara_free(yara);
    yara = NULL;
    yr_finalize();
}
