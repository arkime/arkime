/******************************************************************************/
/* detections.c  -- Detection records that C, lua and python rules raise on a
 *                  session, deduplicated and written to a local file, the
 *                  cluster db detections table and the session itself
 *
 * Copyright Andy Wick
 *
 * SPDX-License-Identifier: Apache-2.0
 */
#include "arkimeconfig.h"
#include "arkime.h"
#include <inttypes.h>
#include <math.h>
#include <sys/socket.h>
#include <arpa/inet.h>
#include <sys/stat.h>
#include <uuid/uuid.h>
#include "siphash.h"

extern uint64_t hashKey[2];

extern ArkimeConfig_t        config;
extern ArkimeThreadData_t    arkimeThreadData[ARKIME_MAX_PACKET_THREADS];


typedef struct {
    char     *id;
    char     *spec;        // as defined, before tuning
    char     *set;         // the tuning's changes to the spec, NULL for none
    GPtrArray *excepts;    // the tuning's except entries for the rule, NULL for none, the tuning owns the entries
    char     *file;        // where it was defined, for tuning to match on
    char     *sigmaLevel;
    char     *sigmaStatus;
    char     *sigmaTags;
    char     *definition;  // the rule's expression, fields or bpf, from its rules file
    char     *name;
    char     *tag;
    char     *ruleJson;    // ,"rule":{...},"vulnerability":...,"threat":... for the ecs doc
    char     *eveMeta;     // "metadata":{...} for the eve line
    char     *category;
    uint32_t  sid;
    uint32_t  rev;
    uint32_t  suppress;
    uint8_t   severity;    // 1 high .. 4 info
    uint8_t   origSeverity; // before tuning
    uint8_t   disabled;    // by tuning
    uint8_t   reenabled;   // a tuning disable matched but an enable won
    uint8_t   scope;
    uint8_t   noSession;
    uint8_t   warned;
    uint8_t   fromRules;   // Defined by a rules file, which can change it when the file reloads
} ArkimeDetectionRule_t;

// A dedup group, per session for the session scope and in groupHash for the others
typedef struct {
    char     *id;
    char     *key;
    uint64_t  firstMs;
    uint64_t  lastMs;
    uint32_t  count;
    uint32_t  rule: 24;
    uint32_t  inDb: 8;
    union {
        uint32_t  windowEnd;
        uint64_t  hash;    // keyed hash of the identifier, only used for the session scope
    };
} ArkimeDetectionGroup_t;

typedef struct {
    GPtrArray *groups;
} ArkimeDetectionSession_t;

// pluginData once the session's final save has run, later detections aren't grouped
#define ARKIME_DETECTION_SAVED      ((ArkimeDetectionSession_t *)1)
#define ARKIME_DETECTION_MAX_GROUPS 256

// Rules are in chunks that never move, packet threads read them without the lock.
// A reload swaps in a new rule, packet threads load the pointer once.
#define ARKIME_DETECTION_CHUNK 1024
G_STATIC_ASSERT(ARKIME_DETECTION_MAX_RULES <= (1 << 24));
LOCAL ArkimeDetectionRule_t **ruleChunks[ARKIME_DETECTION_MAX_RULES / ARKIME_DETECTION_CHUNK];
LOCAL int                     numRules;
LOCAL GHashTable             *ruleIds;  // id -> rule number + 1
LOCAL gboolean                rulesRunning;
LOCAL void                   *tuning;      // rules.c's, used under the rules lock
LOCAL GDestroyNotify          tuningFree;
LOCAL char                   *loadingFile; // the file being loaded, for rules scripts define
LOCAL ARKIME_LOCK_DEFINE(rules);

LOCAL GHashTable            *groupHash;
LOCAL ARKIME_LOCK_DEFINE(groupHash);
LOCAL uint32_t               maxGroups;

LOCAL int                    pluginNum = -1;
LOCAL int                    detectionField = -1;
LOCAL int                    ruleField = -1;

// One per rule in a session's detection array
typedef struct {
    char                      *rule;
    char                      *id;
    int                        severity;
} ArkimeDetectionObject_t;

LOCAL gboolean               sessionFields;
LOCAL gboolean               dbOutput;
LOCAL int                    dbMinSeverity;
LOCAL int                    fileMinSeverity;
LOCAL uint32_t               maxPerSecond;

LOCAL char                  *fileName;
LOCAL gboolean               fileEve;
LOCAL uint32_t               fileRotateSeconds;
LOCAL FILE                  *fileFp;
LOCAL time_t                 fileOpenTime;
LOCAL ino_t                  fileIno;
LOCAL ARKIME_LOCK_DEFINE(file);

LOCAL uint32_t               rateSecond;
LOCAL uint32_t               rateCount;
LOCAL ARKIME_LOCK_DEFINE(rate);
LOCAL uint64_t               statCreated;
LOCAL uint64_t               statSuppressed;
LOCAL uint64_t               statExcepted; // not raised, a tuning except entry matched
LOCAL uint64_t               statDropped;

LOCAL const char            *severityNames[] = {"", "high", "medium", "low", "info"};
LOCAL const char            *scopeNames[] = {"session", "src", "dst", "pair", "global"};

/******************************************************************************/
// Wall clock, so the central forwarder can follow updates even of an old pcap
LOCAL uint64_t arkime_detection_wall_ms()
{
    struct timeval now;
    gettimeofday(&now, NULL);
    return (uint64_t)now.tv_sec * 1000 + now.tv_usec / 1000;
}
/******************************************************************************/
/******************************************************************************/
LOCAL int arkime_detection_severity(const char *str)
{
    if (!str || !*str)
        return 0;
    if (g_ascii_isdigit(*str)) {
        const int s = atoi(str);
        return (s >= 1 && s <= 4) ? s : 0;
    }
    for (int i = 1; i <= 4; i++) {
        if (g_ascii_strcasecmp(str, severityNames[i]) == 0)
            return i;
    }
    if (g_ascii_strcasecmp(str, "critical") == 0)
        return 1;
    return 0;
}
/******************************************************************************/
LOCAL void arkime_detection_json_str(BSB *bsb, const char *str, int len)
{
    if (len < 0)
        len = strlen(str);
    BSB_EXPORT_u08(*bsb, '"');
    arkime_db_js0n_str_unquoted(bsb, (uint8_t *)str, len, TRUE);
    BSB_EXPORT_u08(*bsb, '"');
}
/******************************************************************************/
LOCAL void arkime_detection_json_list(BSB *bsb, char **list)
{
    BSB_EXPORT_u08(*bsb, '[');
    for (int i = 0; list[i]; i++) {
        if (i)
            BSB_EXPORT_u08(*bsb, ',');
        arkime_detection_json_str(bsb, list[i], -1);
    }
    BSB_EXPORT_u08(*bsb, ']');
}
/******************************************************************************/
// A stable sid for a rule that didn't set one, above what public rulesets use
LOCAL uint32_t arkime_detection_hash_sid(const char *id)
{
    return 4000000000U + (arkime_string_hash(id) % 200000000U);
}
/******************************************************************************/
/* spec is name:..;severity:high;category:..;ruleset:..;reference:..;cve:A,B;mitre:T1,T2;
 * scope:session|src|dst|pair|global;suppress:secs;sid:n;rev:n;session:false;tag:.. */
/* Once capture is running a rule with a bad option is skipped, a reload mustn't stop it */
#define ARKIME_DETECTION_BUILD_ERROR(...) do { \
    if (!rulesRunning) \
        LOGEXIT("ERROR - " __VA_ARGS__); \
    LOG("ERROR - " __VA_ARGS__); \
    goto fail; \
} while (0)

LOCAL gboolean arkime_detection_rule_build(ArkimeDetectionRule_t *rule, const char *id, const char *spec, const char *set, const char *definition)
{
    memset(rule, 0, sizeof(*rule));
    rule->spec = g_strdup(spec);
    rule->set = g_strdup(set);
    rule->severity = 3;
    rule->rev = 1;
    rule->suppress = 3600;

    char    *name = NULL, *category = NULL, *ruleset = NULL, *reference = NULL, *ownRuleset = NULL;
    char   **cves = NULL, **mitre = NULL;
    gboolean ok = FALSE;
    // js0n escapes a byte to at most 6
    const int bufLen = 4096 + (definition ? strlen(definition) * 6 : 0);
    char    *buf = g_malloc(bufLen);
    BSB      bsb;

    // The tuning's changes are options after the rule's own, so they win
    char *all = set ? g_strconcat(spec, ";", set, NULL) : g_strdup(spec);
    char **parts = g_strsplit(all, ";", 0);
    g_free(all);
    int specParts = 1;
    for (const char *c = spec; *c; c++)
        specParts += *c == ';';
    for (int i = 0; parts[i]; i++) {
        if (i == specParts)
            rule->origSeverity = rule->severity;
        char *colon = strchr(parts[i], ':');
        if (!parts[i][0])
            continue;
        if (!colon)
            ARKIME_DETECTION_BUILD_ERROR("Detection rule '%s' option '%s' has no value", id, parts[i]);
        *colon = 0;
        const char *k = g_strstrip(parts[i]);
        char       *v = g_strstrip(colon + 1);

        if (strcmp(k, "name") == 0) {
            name = v;
        } else if (strcmp(k, "severity") == 0) {
            rule->severity = arkime_detection_severity(v);
            if (!rule->severity)
                ARKIME_DETECTION_BUILD_ERROR("Detection rule '%s' severity '%s' isn't high, medium, low or info", id, v);
        } else if (strcmp(k, "category") == 0) {
            category = v;
        } else if (strcmp(k, "ruleset") == 0) {
            ruleset = v;
        } else if (strcmp(k, "reference") == 0) {
            reference = v;
        } else if (strcmp(k, "cve") == 0) {
            // A tuning's set comes after the spec, the last one wins
            g_strfreev(cves);
            cves = g_strsplit(v, ",", 0);
        } else if (strcmp(k, "mitre") == 0) {
            g_strfreev(mitre);
            mitre = g_strsplit(v, ",", 0);
        } else if (strcmp(k, "scope") == 0) {
            rule->scope = 255;
            for (int s = 0; s < 5; s++) {
                if (strcmp(v, scopeNames[s]) == 0)
                    rule->scope = s;
            }
            if (rule->scope == 255)
                ARKIME_DETECTION_BUILD_ERROR("Detection rule '%s' scope '%s' isn't session, src, dst, pair or global", id, v);
        } else if (strcmp(k, "suppress") == 0) {
            if (!*v || strspn(v, "0123456789") != strlen(v) || strlen(v) > 9)
                ARKIME_DETECTION_BUILD_ERROR("Detection rule '%s' suppress '%s' isn't a number of seconds", id, v);
            rule->suppress = atoi(v);
        } else if (strcmp(k, "sid") == 0) {
            rule->sid = strtoul(v, NULL, 10);
        } else if (strcmp(k, "rev") == 0) {
            rule->rev = strtoul(v, NULL, 10);
        } else if (strcmp(k, "session") == 0) {
            rule->noSession = strcmp(v, "false") == 0 || strcmp(v, "0") == 0;
        } else if (strcmp(k, "tag") == 0) {
            g_free(rule->tag);
            rule->tag = g_strdup(v);
        } else {
            ARKIME_DETECTION_BUILD_ERROR("Detection rule '%s' has unknown option '%s'", id, k);
        }
    }
    if (!rule->origSeverity)
        rule->origSeverity = rule->severity;

    if (cves) {
        for (int i = 0; cves[i]; i++)
            g_strstrip(cves[i]);
    }
    if (mitre) {
        for (int i = 0; mitre[i]; i++)
            g_strstrip(mitre[i]);
    }

    if (!rule->sid)
        rule->sid = arkime_detection_hash_sid(id);
    rule->name = g_strdup(name && *name ? name : id);
    rule->category = g_strdup(category ? category : "");
    if (!ruleset) {
        const char *dot = strchr(id, '.');
        ruleset = ownRuleset = dot ? g_strndup(id, dot - id) : g_strdup(id);
    } else {
        ruleset = ownRuleset = g_strdup(ruleset);
    }

    BSB_INIT(bsb, buf, bufLen);
    BSB_EXPORT_cstr(bsb, ",\"rule\":{\"id\":");
    arkime_detection_json_str(&bsb, id, -1);
    BSB_EXPORT_cstr(bsb, ",\"name\":");
    arkime_detection_json_str(&bsb, rule->name, -1);
    BSB_EXPORT_cstr(bsb, ",\"ruleset\":");
    arkime_detection_json_str(&bsb, ruleset, -1);
    if (*rule->category) {
        BSB_EXPORT_cstr(bsb, ",\"category\":");
        arkime_detection_json_str(&bsb, rule->category, -1);
    }
    if (reference && *reference) {
        BSB_EXPORT_cstr(bsb, ",\"reference\":");
        arkime_detection_json_str(&bsb, reference, -1);
    }
    if (definition && *definition) {
        BSB_EXPORT_cstr(bsb, ",\"definition\":");
        arkime_detection_json_str(&bsb, definition, -1);
    }
    BSB_EXPORT_sprintf(bsb, ",\"uuid\":\"%u\",\"version\":\"%u\"}", rule->sid, rule->rev);
    if (cves && cves[0]) {
        BSB_EXPORT_cstr(bsb, ",\"vulnerability\":{\"id\":");
        arkime_detection_json_list(&bsb, cves);
        BSB_EXPORT_u08(bsb, '}');
    }
    if (mitre && mitre[0]) {
        BSB_EXPORT_cstr(bsb, ",\"threat\":{\"framework\":\"MITRE ATT&CK\",\"technique\":{\"id\":");
        arkime_detection_json_list(&bsb, mitre);
        BSB_EXPORT_cstr(bsb, "}}");
    }
    if (BSB_IS_ERROR(bsb))
        ARKIME_DETECTION_BUILD_ERROR("Detection rule '%s' options are too long", id);
    rule->ruleJson = g_strndup(buf, BSB_LENGTH(bsb));

    BSB_INIT(bsb, buf, bufLen);
    BSB_EXPORT_cstr(bsb, "\"metadata\":{\"arkime_rule\":[");
    arkime_detection_json_str(&bsb, id, -1);
    BSB_EXPORT_cstr(bsb, "],\"ruleset\":[");
    arkime_detection_json_str(&bsb, ruleset, -1);
    BSB_EXPORT_u08(bsb, ']');
    if (cves && cves[0]) {
        BSB_EXPORT_cstr(bsb, ",\"cve\":");
        arkime_detection_json_list(&bsb, cves);
    }
    if (mitre && mitre[0]) {
        BSB_EXPORT_cstr(bsb, ",\"mitre_technique_id\":");
        arkime_detection_json_list(&bsb, mitre);
    }
    if (reference && *reference) {
        BSB_EXPORT_cstr(bsb, ",\"reference\":[");
        arkime_detection_json_str(&bsb, reference, -1);
        BSB_EXPORT_u08(bsb, ']');
    }
    BSB_EXPORT_u08(bsb, '}');
    if (BSB_IS_ERROR(bsb))
        ARKIME_DETECTION_BUILD_ERROR("Detection rule '%s' options are too long", id);
    rule->eveMeta = g_strndup(buf, BSB_LENGTH(bsb));
    ok = TRUE;

fail:
    g_free(buf);
    g_free(ownRuleset);
    g_strfreev(cves);
    g_strfreev(mitre);
    g_strfreev(parts);

    if (ok && config.debug)
        LOG("Detection rule %s sid %u severity %s scope %s suppress %u", id, rule->sid, severityNames[rule->severity], scopeNames[rule->scope], rule->suppress);
    return ok;
}
/******************************************************************************/
LOCAL ArkimeDetectionRule_t **arkime_detection_rule_slot(int r)
{
    return &ARKIME_THREAD_ATOMIC_LOAD(ruleChunks[r / ARKIME_DETECTION_CHUNK])[r % ARKIME_DETECTION_CHUNK];
}
/******************************************************************************/
// Not the id, which the new rule keeps
LOCAL void arkime_detection_rule_free(gpointer data)
{
    ArkimeDetectionRule_t *old = data;
    g_free(old->spec);
    g_free(old->set);
    if (old->excepts)
        g_ptr_array_free(old->excepts, TRUE);
    g_free(old->file);
    g_free(old->sigmaLevel);
    g_free(old->sigmaStatus);
    g_free(old->sigmaTags);
    g_free(old->definition);
    g_free(old->name);
    g_free(old->tag);
    g_free(old->ruleJson);
    g_free(old->eveMeta);
    g_free(old->category);
    g_free(old);
}
/******************************************************************************/
/* The same id again returns the rule already defined, each script interpreter defines its
 * rules.  A rules file that reloads with new options for its own rule changes it, the old
 * strings are freed later since packet threads may be using them. */
/* Once capture is running a bad rule is skipped, a reload mustn't stop it */
#define ARKIME_DETECTION_DEFINE_ERROR(...) do { \
    if (!rulesRunning) \
        LOGEXIT("ERROR - " __VA_ARGS__); \
    LOG("ERROR - " __VA_ARGS__); \
    return -1; \
} while (0)

// Called with the rules lock, the tuning's changes for a rule, NULL for none. excepts can be NULL when not wanted
LOCAL char *arkime_detection_tune(const char *id, const char *spec, const ArkimeDetectionSource_t *src, gboolean *disabled, gboolean *reenabled, GPtrArray **excepts)
{
    *disabled = *reenabled = FALSE;
    if (excepts)
        *excepts = NULL;
    if (!tuning)
        return NULL;
    return arkime_rules_tuning_apply(tuning, id, spec, src, disabled, reenabled, excepts);
}
/******************************************************************************/
LOCAL void arkime_detection_rule_source(ArkimeDetectionRule_t *rule, const ArkimeDetectionSource_t *src, gboolean disabled, gboolean reenabled)
{
    rule->file = g_strdup(src->file);
    rule->sigmaLevel = g_strdup(src->sigmaLevel);
    rule->sigmaStatus = g_strdup(src->sigmaStatus);
    rule->sigmaTags = g_strdup(src->sigmaTags);
    rule->definition = g_strdup(src->definition);
    rule->disabled = disabled;
    rule->reenabled = reenabled;
}
/******************************************************************************/
LOCAL gboolean arkime_detection_source_same(const ArkimeDetectionRule_t *rule, const ArkimeDetectionSource_t *src)
{
    return g_strcmp0(rule->file, src->file) == 0 && g_strcmp0(rule->sigmaLevel, src->sigmaLevel) == 0 &&
           g_strcmp0(rule->sigmaStatus, src->sigmaStatus) == 0 && g_strcmp0(rule->sigmaTags, src->sigmaTags) == 0 &&
           g_strcmp0(rule->definition, src->definition) == 0;
}
/******************************************************************************/
LOCAL int arkime_detection_define_from(const char *id, const char *spec, const ArkimeDetectionSource_t *src, gboolean fromRules)
{
    if (!id || !*id)
        ARKIME_DETECTION_DEFINE_ERROR("A detection rule needs an id");

    for (const char *c = id; *c; c++) {
        if (!g_ascii_isalnum(*c) && !strchr("._-:", *c))
            ARKIME_DETECTION_DEFINE_ERROR("Detection rule id '%s' can only have letters, digits and . _ - :", id);
    }

    if (!spec)
        spec = "";

    ARKIME_LOCK(rules);
    // Scripts and C detections define their rules while their file loads
    const ArkimeDetectionSource_t loadingSrc = {loadingFile, NULL, NULL, NULL, NULL};
    if (!src)
        src = &loadingSrc;
    if (!ruleIds)
        ruleIds = g_hash_table_new(g_str_hash, g_str_equal);
    const int found = GPOINTER_TO_INT(g_hash_table_lookup(ruleIds, id)) - 1;
    if (found >= 0) {
        const int r = found;
        ArkimeDetectionRule_t **slot = arkime_detection_rule_slot(r);
        ArkimeDetectionRule_t *rule = *slot;
        // A rules file rule with the same options can still have moved file or changed Sigma metadata, which tuning matches on
        const gboolean sameSpec = strcmp(rule->spec, spec) == 0;
        if (sameSpec && (!fromRules || !rule->fromRules || arkime_detection_source_same(rule, src))) {
            ARKIME_UNLOCK(rules);
            return r;
        }
        if (fromRules && rule->fromRules) {
            gboolean disabled, reenabled;
            GPtrArray *excepts;
            char *set = arkime_detection_tune(id, spec, src, &disabled, &reenabled, &excepts);
            ArkimeDetectionRule_t *next = g_new(ArkimeDetectionRule_t, 1);
            const gboolean built = arkime_detection_rule_build(next, id, spec, set, src->definition);
            next->excepts = excepts;
            g_free(set);
            if (!built) {
                arkime_detection_rule_free(next);
                ARKIME_UNLOCK(rules);
                return -1;
            }
            arkime_detection_rule_source(next, src, disabled, reenabled);
            next->id = rule->id;
            next->fromRules = 1;
            ARKIME_THREAD_ATOMIC_STORE(*slot, next);
            arkime_free_later(rule, arkime_detection_rule_free);
            if (!sameSpec)
                LOG("Detection rule '%s' changed to '%s'", id, spec);
        } else if (!rule->warned) {
            // Each script interpreter defines its rules again, so only once
            rule->warned = 1;
            LOG("WARNING - Detection rule '%s' is defined again with different options, keeping the first: '%s', ignoring: '%s'", id, rule->spec, spec);
        }
        ARKIME_UNLOCK(rules);
        return r;
    }

    const int r = numRules;
    if (r >= ARKIME_DETECTION_MAX_RULES) {
        ARKIME_UNLOCK(rules);
        ARKIME_DETECTION_DEFINE_ERROR("Too many detection rules, at most %d, leaving out '%s'", ARKIME_DETECTION_MAX_RULES, id);
    }

    gboolean disabled, reenabled;
    GPtrArray *excepts;
    char *set = arkime_detection_tune(id, spec, src, &disabled, &reenabled, &excepts);
    ArkimeDetectionRule_t *rule = g_new(ArkimeDetectionRule_t, 1);
    const gboolean built = arkime_detection_rule_build(rule, id, spec, set, src->definition);
    rule->excepts = excepts;
    g_free(set);
    if (!built) {
        arkime_detection_rule_free(rule);
        ARKIME_UNLOCK(rules);
        return -1;
    }
    arkime_detection_rule_source(rule, src, disabled, reenabled);
    rule->id = g_strdup(id);
    rule->fromRules = fromRules;

    if (r % ARKIME_DETECTION_CHUNK == 0)
        ARKIME_THREAD_ATOMIC_STORE(ruleChunks[r / ARKIME_DETECTION_CHUNK], g_new0(ArkimeDetectionRule_t *, ARKIME_DETECTION_CHUNK));
    ARKIME_THREAD_ATOMIC_STORE(*arkime_detection_rule_slot(r), rule);
    g_hash_table_insert(ruleIds, rule->id, GINT_TO_POINTER(r + 1));
    ARKIME_THREAD_ATOMIC_STORE(numRules, r + 1);
    ARKIME_UNLOCK(rules);
    return r;
}
/******************************************************************************/
int arkime_detection_define(const char *id, const char *spec)
{
    return arkime_detection_define_from(id, spec, NULL, FALSE);
}
/******************************************************************************/
int arkime_detection_define_rules(const char *id, const char *spec, const ArkimeDetectionSource_t *src)
{
    return arkime_detection_define_from(id, spec, src, TRUE);
}
/******************************************************************************/
// Has tuning turned the rule off. A rules file's rule can share its detection, so raising it
// doesn't check, a source like YARA whose rules each have their own checks before raising.
gboolean arkime_detection_rule_disabled(int ruleNum)
{
    if (ruleNum < 0 || ruleNum >= ARKIME_THREAD_ATOMIC_LOAD(numRules))
        return TRUE;
    return ARKIME_THREAD_ATOMIC_LOAD(*arkime_detection_rule_slot(ruleNum))->disabled;
}
/******************************************************************************/
// Main thread, around loading a file that may define detections
void arkime_detection_loading_file(const char *path)
{
    ARKIME_LOCK(rules);
    g_free(loadingFile);
    loadingFile = g_strdup(path);
    ARKIME_UNLOCK(rules);
}
/******************************************************************************/
// Would the tuning turn off this rule, so a rules file needn't compile a rule that only raises it
gboolean arkime_detection_tuned_off(const char *id, const char *spec, const ArkimeDetectionSource_t *src)
{
    gboolean disabled, reenabled;
    ARKIME_LOCK(rules);
    g_free(arkime_detection_tune(id, spec, src, &disabled, &reenabled, NULL));
    ARKIME_UNLOCK(rules);
    return disabled;
}
/******************************************************************************/
// Is a tuning's change to a spec good, at startup a bad one exits
gboolean arkime_detection_spec_ok(const char *what, const char *spec)
{
    ArkimeDetectionRule_t rule;
    const gboolean ok = arkime_detection_rule_build(&rule, what, "", spec, NULL);
    g_free(rule.spec);
    g_free(rule.set);
    g_free(rule.name);
    g_free(rule.tag);
    g_free(rule.ruleJson);
    g_free(rule.eveMeta);
    g_free(rule.category);
    return ok;
}
/******************************************************************************/
/* Main thread, use a new tuning, NULL for none, and tune every rule again. A rule whose
 * tuning changed is swapped for a new one, the old freed later like a rules file reload. */
void arkime_detection_tuning_use(void *newTuning, GDestroyNotify freeFunc)
{
    ARKIME_LOCK(rules);
    void *old = tuning;
    const GDestroyNotify oldFree = tuningFree;
    tuning = newTuning;
    tuningFree = freeFunc;

    for (int r = 0; r < numRules; r++) {
        ArkimeDetectionRule_t **slot = arkime_detection_rule_slot(r);
        ArkimeDetectionRule_t *rule = *slot;
        const ArkimeDetectionSource_t src = {rule->file, rule->sigmaLevel, rule->sigmaStatus, rule->sigmaTags, rule->definition};
        gboolean disabled, reenabled;
        GPtrArray *excepts;
        char *set = arkime_detection_tune(rule->id, rule->spec, &src, &disabled, &reenabled, &excepts);
        // The old tuning's except entries are freed, so a rule with any always changes
        if (!excepts && !rule->excepts && disabled == rule->disabled && reenabled == rule->reenabled && g_strcmp0(set, rule->set) == 0) {
            g_free(set);
            continue;
        }
        ArkimeDetectionRule_t *next = g_new(ArkimeDetectionRule_t, 1);
        const gboolean built = arkime_detection_rule_build(next, rule->id, rule->spec, set, rule->definition);
        next->excepts = excepts;
        g_free(set);
        if (!built) {
            arkime_detection_rule_free(next);
            continue;
        }
        arkime_detection_rule_source(next, &src, disabled, reenabled);
        next->id = rule->id;
        next->fromRules = rule->fromRules;
        next->warned = rule->warned;
        ARKIME_THREAD_ATOMIC_STORE(*slot, next);
        arkime_free_later(rule, arkime_detection_rule_free);
    }
    ARKIME_UNLOCK(rules);

    // Packet threads may be checking its except entries
    if (old && oldFree)
        arkime_free_later(old, oldFree);
}
/******************************************************************************/
void arkime_detection_tuning_counts(int *disabled, int *reenabled, int *modified, int *excepted)
{
    *disabled = *reenabled = *modified = *excepted = 0;
    ARKIME_LOCK(rules);
    for (int r = 0; r < numRules; r++) {
        const ArkimeDetectionRule_t *rule = *arkime_detection_rule_slot(r);
        *disabled += rule->disabled;
        *reenabled += rule->reenabled;
        *modified += !rule->disabled && rule->set != NULL;
        *excepted += !rule->disabled && rule->excepts != NULL;
    }
    ARKIME_UNLOCK(rules);
}
/******************************************************************************/
int arkime_detection_rule_count()
{
    return ARKIME_THREAD_ATOMIC_LOAD(numRules);
}
/******************************************************************************/
const char *arkime_detection_rule_id(int rule)
{
    if (rule < 0 || rule >= ARKIME_THREAD_ATOMIC_LOAD(numRules))
        return NULL;
    return ARKIME_THREAD_ATOMIC_LOAD(*arkime_detection_rule_slot(rule))->id;
}
/******************************************************************************/
void arkime_detection_evidence_init(ArkimeDetectionEvidence_t *ev)
{
    BSB_INIT(ev->bsb, ev->buf, sizeof(ev->buf));
    BSB_EXPORT_u08(ev->bsb, '{');
    ev->num = 0;
}
/******************************************************************************/
LOCAL gboolean arkime_detection_evidence_key(ArkimeDetectionEvidence_t *ev, const char *key)
{
    // Leave room for the closing brace
    if (BSB_IS_ERROR(ev->bsb) || BSB_REMAINING(ev->bsb) < (int)strlen(key) * 6 + 8)
        return FALSE;
    if (ev->num++)
        BSB_EXPORT_u08(ev->bsb, ',');
    arkime_detection_json_str(&ev->bsb, key, -1);
    BSB_EXPORT_u08(ev->bsb, ':');
    return TRUE;
}
/******************************************************************************/
LOCAL void arkime_detection_evidence_check(ArkimeDetectionEvidence_t *ev, uint8_t *start, int num)
{
    // Too long, take the value back out
    if (BSB_IS_ERROR(ev->bsb) || BSB_REMAINING(ev->bsb) < 2) {
        BSB_INIT(ev->bsb, ev->buf, sizeof(ev->buf));
        BSB_EXPORT_skip(ev->bsb, start - ev->buf);
        ev->num = num;
    }
}
/******************************************************************************/
#define ARKIME_DETECTION_MAX_EVIDENCE_STR 1024
void arkime_detection_evidence_str(ArkimeDetectionEvidence_t *ev, const char *key, const char *str, int len)
{
    uint8_t *start = BSB_WORK_PTR(ev->bsb);
    const int num = ev->num;
    if (!arkime_detection_evidence_key(ev, key))
        return;
    if (len < 0)
        len = strlen(str);
    arkime_detection_json_str(&ev->bsb, str, MIN(len, ARKIME_DETECTION_MAX_EVIDENCE_STR));
    arkime_detection_evidence_check(ev, start, num);
}
/******************************************************************************/
void arkime_detection_evidence_str_array(ArkimeDetectionEvidence_t *ev, const char *key, const char **strs, const int *lens, int n)
{
    uint8_t *start = BSB_WORK_PTR(ev->bsb);
    const int num = ev->num;
    if (!arkime_detection_evidence_key(ev, key))
        return;
    BSB_EXPORT_u08(ev->bsb, '[');
    for (int i = 0; i < n; i++) {
        if (i)
            BSB_EXPORT_u08(ev->bsb, ',');
        const int len = lens && lens[i] >= 0 ? lens[i] : (int)strlen(strs[i]);
        arkime_detection_json_str(&ev->bsb, strs[i], MIN(len, ARKIME_DETECTION_MAX_EVIDENCE_STR));
    }
    BSB_EXPORT_u08(ev->bsb, ']');
    arkime_detection_evidence_check(ev, start, num);
}
/******************************************************************************/
void arkime_detection_evidence_int(ArkimeDetectionEvidence_t *ev, const char *key, int64_t value)
{
    uint8_t *start = BSB_WORK_PTR(ev->bsb);
    const int num = ev->num;
    if (!arkime_detection_evidence_key(ev, key))
        return;
    BSB_EXPORT_sprintf(ev->bsb, "%" PRId64, value);
    arkime_detection_evidence_check(ev, start, num);
}
/******************************************************************************/
void arkime_detection_evidence_int_array(ArkimeDetectionEvidence_t *ev, const char *key, const int64_t *values, int n)
{
    uint8_t *start = BSB_WORK_PTR(ev->bsb);
    const int num = ev->num;
    if (!arkime_detection_evidence_key(ev, key))
        return;
    BSB_EXPORT_u08(ev->bsb, '[');
    for (int i = 0; i < n; i++) {
        if (i)
            BSB_EXPORT_u08(ev->bsb, ',');
        BSB_EXPORT_sprintf(ev->bsb, "%" PRId64, values[i]);
    }
    BSB_EXPORT_u08(ev->bsb, ']');
    arkime_detection_evidence_check(ev, start, num);
}
/******************************************************************************/
void arkime_detection_evidence_double(ArkimeDetectionEvidence_t *ev, const char *key, double value)
{
    uint8_t *start = BSB_WORK_PTR(ev->bsb);
    const int num = ev->num;
    if (!arkime_detection_evidence_key(ev, key))
        return;
    if (isfinite(value))
        BSB_EXPORT_sprintf(ev->bsb, "%.17g", value);
    else
        BSB_EXPORT_cstr(ev->bsb, "null");
    arkime_detection_evidence_check(ev, start, num);
}
/******************************************************************************/
void arkime_detection_evidence_bool(ArkimeDetectionEvidence_t *ev, const char *key, gboolean value)
{
    uint8_t *start = BSB_WORK_PTR(ev->bsb);
    const int num = ev->num;
    if (!arkime_detection_evidence_key(ev, key))
        return;
    if (value)
        BSB_EXPORT_cstr(ev->bsb, "true");
    else
        BSB_EXPORT_cstr(ev->bsb, "false");
    arkime_detection_evidence_check(ev, start, num);
}
/******************************************************************************/
LOCAL void arkime_detection_ip(const struct in6_addr *addr, char *buf, int len)
{
    if (IN6_IS_ADDR_V4MAPPED(addr)) {
        const uint32_t ip = ARKIME_V6_TO_V4(*addr);
        snprintf(buf, len, "%u.%u.%u.%u", ip & 0xff, (ip >> 8) & 0xff, (ip >> 16) & 0xff, (ip >> 24) & 0xff);
    } else {
        inet_ntop(AF_INET6, addr, buf, len);
    }
}
/******************************************************************************/
LOCAL const char *arkime_detection_proto(int ipProtocol)
{
    switch (ipProtocol) {
    case IPPROTO_TCP:
        return "tcp";
    case IPPROTO_UDP:
        return "udp";
    case IPPROTO_ICMP:
        return "icmp";
    case IPPROTO_ICMPV6:
        return "ipv6-icmp";
    case IPPROTO_SCTP:
        return "sctp";
    case IPPROTO_ESP:
        return "esp";
    default:
        return NULL;
    }
}
/******************************************************************************/
// The week of the year like db.pl's weekly indices, the start of every detection id
LOCAL int arkime_detection_week(time_t t, char *buf, int len)
{
    struct tm tm;
    gmtime_r(&t, &tm);
    return snprintf(buf, len, "%02dw%02d", tm.tm_year % 100, tm.tm_yday / 7);
}
/******************************************************************************/
LOCAL char *arkime_detection_new_id(time_t t)
{
    char   id[60];
    int    len = arkime_detection_week(t, id, sizeof(id));
    uuid_t uuid;

    id[len++] = '-';
    uuid_generate(uuid);
    gint state = 0, save = 0;
    len += g_base64_encode_step(uuid, sizeof(uuid_t), FALSE, id + len, &state, &save);
    len += g_base64_encode_close(FALSE, id + len, &state, &save);
    while (len > 0 && id[len - 1] == '=')
        len--;
    id[len] = 0;
    for (int i = 0; i < len; i++) {
        if (id[i] == '+') id[i] = '-';
        else if (id[i] == '/') id[i] = '_';
    }
    return g_strdup(id);
}
/******************************************************************************/
LOCAL void arkime_detection_iso(BSB *bsb, uint64_t ms, gboolean eve, int usec)
{
    struct tm tm;
    time_t    t = ms / 1000;
    char      buf[40];

    gmtime_r(&t, &tm);
    strftime(buf, sizeof(buf), "%Y-%m-%dT%H:%M:%S", &tm);
    if (eve)
        BSB_EXPORT_sprintf(*bsb, "\"%s.%06d+0000\"", buf, usec);
    else
        BSB_EXPORT_sprintf(*bsb, "\"%s.%03dZ\"", buf, (int)(ms % 1000));
}
/******************************************************************************/
typedef struct {
    ArkimeSession_t       *session;
    ArkimeDetectionRule_t *rule;
    const char            *id;
    const char            *key;
    const char            *msg;
    const char            *evidence;
    const char            *identifier;
    gchar                 *communityId;
    uint64_t               ms;
    int                    msgLen;
    int                    evidenceLen;
    int                    identifierLen;
    int                    usec;
    char                   srcIp[INET6_ADDRSTRLEN];
    char                   dstIp[INET6_ADDRSTRLEN];
} ArkimeDetectionInfo_t;
/******************************************************************************/
LOCAL gboolean arkime_detection_has_src(const ArkimeDetectionInfo_t *info)
{
    return info->rule->scope != ARKIME_DETECTION_SCOPE_DST && info->rule->scope != ARKIME_DETECTION_SCOPE_GLOBAL;
}
/******************************************************************************/
LOCAL gboolean arkime_detection_has_dst(const ArkimeDetectionInfo_t *info)
{
    return info->rule->scope != ARKIME_DETECTION_SCOPE_SRC && info->rule->scope != ARKIME_DETECTION_SCOPE_GLOBAL;
}
/******************************************************************************/
LOCAL gboolean arkime_detection_has_ports(const ArkimeDetectionInfo_t *info)
{
    return info->rule->scope == ARKIME_DETECTION_SCOPE_SESSION && arkime_detection_proto(info->session->ipProtocol) &&
           info->session->ipProtocol != IPPROTO_ICMP && info->session->ipProtocol != IPPROTO_ICMPV6 && info->session->ipProtocol != IPPROTO_ESP;
}
/******************************************************************************/
// The ecs doc, both the db one and the file one
// Shared by every detection of the session, like suricata's flow_id
LOCAL uint64_t arkime_detection_flow_id(const ArkimeSession_t *session)
{
    return ((((uint64_t)session->ses_hash) << 20) ^ ((uint64_t)session->firstPacket.tv_sec * 1000000 + session->firstPacket.tv_usec)) & 0xfffffffffffffULL;
}
/******************************************************************************/
LOCAL void arkime_detection_ecs(BSB *bsb, const ArkimeDetectionInfo_t *info)
{
    const ArkimeDetectionRule_t *rule = info->rule;
    const ArkimeSession_t       *session = info->session;

    BSB_EXPORT_cstr(*bsb, "{\"@timestamp\":");
    arkime_detection_iso(bsb, info->ms, FALSE, 0);
    BSB_EXPORT_cstr(*bsb, ",\"event\":{\"kind\":\"alert\",\"category\":[\"intrusion_detection\"],\"type\":[\"info\"],\"module\":\"arkime\",\"dataset\":\"arkime.detection\",\"id\":\"");
    BSB_EXPORT_ptr(*bsb, info->id, strlen(info->id));
    BSB_EXPORT_sprintf(*bsb, "\",\"severity\":%d,\"created\":", rule->severity);
    struct timeval now;
    gettimeofday(&now, NULL);
    arkime_detection_iso(bsb, (uint64_t)now.tv_sec * 1000 + now.tv_usec / 1000, FALSE, 0);
    BSB_EXPORT_u08(*bsb, '}');

    const char *ruleJson = rule->ruleJson;
    BSB_EXPORT_ptr(*bsb, ruleJson, strlen(ruleJson));

    BSB_EXPORT_cstr(*bsb, ",\"message\":");
    if (info->msgLen)
        arkime_detection_json_str(bsb, info->msg, info->msgLen);
    else
        arkime_detection_json_str(bsb, rule->name, -1);

    if (arkime_detection_has_src(info)) {
        BSB_EXPORT_sprintf(*bsb, ",\"source\":{\"ip\":\"%s\"", info->srcIp);
        if (arkime_detection_has_ports(info))
            BSB_EXPORT_sprintf(*bsb, ",\"port\":%u", session->port1);
        BSB_EXPORT_u08(*bsb, '}');
    }
    if (arkime_detection_has_dst(info)) {
        BSB_EXPORT_sprintf(*bsb, ",\"destination\":{\"ip\":\"%s\"", info->dstIp);
        if (arkime_detection_has_ports(info))
            BSB_EXPORT_sprintf(*bsb, ",\"port\":%u", session->port2);
        BSB_EXPORT_u08(*bsb, '}');
    }

    const char *proto = arkime_detection_proto(session->ipProtocol);
    if (rule->scope == ARKIME_DETECTION_SCOPE_SESSION && (proto || info->communityId)) {
        BSB_EXPORT_cstr(*bsb, ",\"network\":{");
        if (proto)
            BSB_EXPORT_sprintf(*bsb, "\"transport\":\"%s\"%s", proto, info->communityId ? "," : "");
        if (info->communityId)
            BSB_EXPORT_sprintf(*bsb, "\"community_id\":\"1:%s\"", info->communityId);
        BSB_EXPORT_u08(*bsb, '}');
    }

    BSB_EXPORT_cstr(*bsb, ",\"observer\":{\"name\":");
    arkime_detection_json_str(bsb, config.nodeName, -1);
    BSB_EXPORT_cstr(*bsb, ",\"hostname\":");
    arkime_detection_json_str(bsb, config.hostName, -1);
    BSB_EXPORT_cstr(*bsb, ",\"product\":\"Arkime\",\"type\":\"sensor\"}");

    BSB_EXPORT_cstr(*bsb, ",\"arkime\":{\"key\":\"");
    BSB_EXPORT_ptr(*bsb, info->key, strlen(info->key));
    BSB_EXPORT_sprintf(*bsb, "\",\"scope\":\"%s\",\"sid\":%u,\"severity\":\"%s\",\"node\":", scopeNames[rule->scope], rule->sid, severityNames[rule->severity]);
    arkime_detection_json_str(bsb, config.nodeName, -1);
    if (rule->origSeverity != rule->severity)
        BSB_EXPORT_sprintf(*bsb, ",\"severity_original\":\"%s\"", severityNames[rule->origSeverity]);
    if (info->identifierLen) {
        BSB_EXPORT_cstr(*bsb, ",\"identifier\":");
        arkime_detection_json_str(bsb, info->identifier, info->identifierLen);
    }
    BSB_EXPORT_sprintf(*bsb, ",\"session\":{\"firstPacket\":%" PRIu64 ",\"ipProtocol\":%u,\"flowId\":%" PRIu64 "}", (uint64_t)session->firstPacket.tv_sec * 1000 + session->firstPacket.tv_usec / 1000, session->ipProtocol, arkime_detection_flow_id(session));
    if (info->evidenceLen > 2) {
        BSB_EXPORT_cstr(*bsb, ",\"evidence\":");
        BSB_EXPORT_ptr(*bsb, info->evidence, info->evidenceLen);
    }
    BSB_EXPORT_u08(*bsb, '}');

    BSB_EXPORT_sprintf(*bsb, ",\"seen\":{\"first\":%" PRIu64 ",\"last\":%" PRIu64 ",\"count\":1,\"updated\":%" PRIu64 "},\"triage\":{\"status\":\"new\"}}", info->ms, info->ms, arkime_detection_wall_ms());
}
/******************************************************************************/
// Suricata's eve alert record, with the arkime extras eve readers skip
LOCAL void arkime_detection_eve(BSB *bsb, const ArkimeDetectionInfo_t *info)
{
    const ArkimeDetectionRule_t *rule = info->rule;
    const ArkimeSession_t       *session = info->session;

    BSB_EXPORT_cstr(*bsb, "{\"timestamp\":");
    arkime_detection_iso(bsb, info->ms, TRUE, info->usec);
    BSB_EXPORT_sprintf(*bsb, ",\"flow_id\":%" PRIu64 ",\"event_type\":\"alert\"", arkime_detection_flow_id(session));

    if (arkime_detection_has_src(info)) {
        BSB_EXPORT_sprintf(*bsb, ",\"src_ip\":\"%s\"", info->srcIp);
        if (arkime_detection_has_ports(info))
            BSB_EXPORT_sprintf(*bsb, ",\"src_port\":%u", session->port1);
    }
    if (arkime_detection_has_dst(info)) {
        BSB_EXPORT_sprintf(*bsb, ",\"dest_ip\":\"%s\"", info->dstIp);
        if (arkime_detection_has_ports(info))
            BSB_EXPORT_sprintf(*bsb, ",\"dest_port\":%u", session->port2);
    }

    const char *proto = arkime_detection_proto(session->ipProtocol);
    if (proto && rule->scope == ARKIME_DETECTION_SCOPE_SESSION) {
        char upper[20];
        if (session->ipProtocol == IPPROTO_ICMPV6) {
            g_strlcpy(upper, "IPv6-ICMP", sizeof(upper));
        } else {
            g_strlcpy(upper, proto, sizeof(upper));
            for (char *c = upper; *c; c++)
                *c = g_ascii_toupper(*c);
        }
        BSB_EXPORT_sprintf(*bsb, ",\"proto\":\"%s\"", upper);
    }
    if (info->communityId && rule->scope == ARKIME_DETECTION_SCOPE_SESSION)
        BSB_EXPORT_sprintf(*bsb, ",\"community_id\":\"1:%s\"", info->communityId);

    BSB_EXPORT_cstr(*bsb, ",\"host\":");
    arkime_detection_json_str(bsb, config.nodeName, -1);

    BSB_EXPORT_sprintf(*bsb, ",\"alert\":{\"action\":\"allowed\",\"gid\":1,\"signature_id\":%u,\"rev\":%u,\"signature\":", rule->sid, rule->rev);
    arkime_detection_json_str(bsb, rule->name, -1);
    BSB_EXPORT_cstr(*bsb, ",\"category\":");
    arkime_detection_json_str(bsb, rule->category, -1);
    BSB_EXPORT_sprintf(*bsb, ",\"severity\":%d,", MIN(rule->severity, 3));
    const char *eveMeta = rule->eveMeta;
    BSB_EXPORT_ptr(*bsb, eveMeta, strlen(eveMeta));
    BSB_EXPORT_u08(*bsb, '}');

    BSB_EXPORT_cstr(*bsb, ",\"arkime\":{\"id\":\"");
    BSB_EXPORT_ptr(*bsb, info->id, strlen(info->id));
    BSB_EXPORT_cstr(*bsb, "\",\"key\":\"");
    BSB_EXPORT_ptr(*bsb, info->key, strlen(info->key));
    BSB_EXPORT_sprintf(*bsb, "\",\"rule\":\"%s\",\"scope\":\"%s\",\"severity\":\"%s\",", rule->id, scopeNames[rule->scope], severityNames[rule->severity]);
    if (rule->origSeverity != rule->severity)
        BSB_EXPORT_sprintf(*bsb, "\"severity_original\":\"%s\",", severityNames[rule->origSeverity]);
    BSB_EXPORT_cstr(*bsb, "\"message\":");
    if (info->msgLen)
        arkime_detection_json_str(bsb, info->msg, info->msgLen);
    else
        arkime_detection_json_str(bsb, rule->name, -1);
    if (info->evidenceLen > 2) {
        BSB_EXPORT_cstr(*bsb, ",\"evidence\":");
        BSB_EXPORT_ptr(*bsb, info->evidence, info->evidenceLen);
    }
    BSB_EXPORT_cstr(*bsb, "}}");
}
/******************************************************************************/
// Called with the file lock held
LOCAL gboolean arkime_detection_file_open()
{
    if (fileFp)
        return TRUE;
    fileFp = fopen(fileName, "a");
    if (!fileFp) {
        LOG_RATE(60, "ERROR - Couldn't open detections file %s: %s", fileName, strerror(errno));
        return FALSE;
    }
    setvbuf(fileFp, NULL, _IOFBF, 0x10000);
    fileOpenTime = time(NULL);
    struct stat st;
    fileIno = fstat(fileno(fileFp), &st) == 0 ? st.st_ino : 0;
    return TRUE;
}
/******************************************************************************/
LOCAL void arkime_detection_file_write(const char *line, int len)
{
    ARKIME_LOCK(file);
    if (arkime_detection_file_open()) {
        if (fwrite(line, 1, len, fileFp) != (size_t)len) {
            LOG_RATE(60, "ERROR - Couldn't write detections file %s: %s", fileName, strerror(errno));
            fclose(fileFp);
            fileFp = NULL;
        }
    }
    ARKIME_UNLOCK(file);
}
/******************************************************************************/
// Called with the file lock held
LOCAL void arkime_detection_file_rotate()
{
    fclose(fileFp);
    fileFp = NULL;

    char      ts[40];
    struct tm tm;
    const time_t now = time(NULL);
    localtime_r(&now, &tm);
    strftime(ts, sizeof(ts), "%Y-%m-%d-%H-%M-%S", &tm);

    char *rotated;
    const char *dot = strrchr(fileName, '.');
    const char *slash = strrchr(fileName, '/');
    if (dot && (!slash || dot > slash))
        rotated = g_strdup_printf("%.*s.%s%s", (int)(dot - fileName), fileName, ts, dot);
    else
        rotated = g_strdup_printf("%s.%s", fileName, ts);
    if (rename(fileName, rotated) != 0)
        LOG("ERROR - Couldn't rename %s to %s: %s", fileName, rotated, strerror(errno));
    g_free(rotated);
}
/******************************************************************************/
LOCAL int arkime_detection_db_update(ArkimeDetectionGroup_t *group)
{
    if (!group->inDb || group->count <= 1)
        return 0;
    char json[200];
    const int len = snprintf(json, sizeof(json), "{\"seen\":{\"first\":%" PRIu64 ",\"last\":%" PRIu64 ",\"count\":%u,\"updated\":%" PRIu64 "}}", group->firstMs, group->lastMs, group->count, arkime_detection_wall_ms());
    arkime_db_cluster_update("detections", group->id, json, len);
    return 1;
}
/******************************************************************************/
LOCAL void arkime_detection_group_free(ArkimeDetectionGroup_t *group)
{
    g_free(group->id);
    g_free(group->key);
    ARKIME_TYPE_FREE(ArkimeDetectionGroup_t, group);
}
/******************************************************************************/
LOCAL void arkime_detection_object_save(BSB *jbsb, ArkimeFieldObject_t *object, ArkimeSession_t *UNUSED(session))
{
    const ArkimeDetectionObject_t *ds = (ArkimeDetectionObject_t *)object->object;

    BSB_EXPORT_cstr(*jbsb, "{\"rule\":");
    arkime_db_js0n_str(jbsb, (uint8_t *)ds->rule, TRUE);
    if (ds->id) {
        BSB_EXPORT_cstr(*jbsb, ",\"id\":");
        arkime_db_js0n_str(jbsb, (uint8_t *)ds->id, TRUE);
    }
    BSB_EXPORT_sprintf(*jbsb, ",\"severity\":%d}", ds->severity);
}
/******************************************************************************/
LOCAL void arkime_detection_object_free(ArkimeFieldObject_t *object)
{
    ArkimeDetectionObject_t *ds = (ArkimeDetectionObject_t *)object->object;

    g_free(ds->rule);
    g_free(ds->id);
    ARKIME_TYPE_FREE(ArkimeDetectionObject_t, ds);
    ARKIME_TYPE_FREE(ArkimeFieldObject_t, object);
}
/******************************************************************************/
LOCAL uint32_t arkime_detection_object_hash(const void *key)
{
    const ArkimeDetectionObject_t *ds = (const ArkimeDetectionObject_t *)key;
    return arkime_string_hash(ds->rule) ^ (ds->id ? arkime_string_hash(ds->id) : 0);
}
/******************************************************************************/
LOCAL int arkime_detection_object_cmp(const void *keyv, const void *elementv)
{
    const ArkimeDetectionObject_t *key = (const ArkimeDetectionObject_t *)keyv;
    const ArkimeFieldObject_t *element = (const ArkimeFieldObject_t *)elementv;

    const ArkimeDetectionObject_t *ds = (const ArkimeDetectionObject_t *)element->object;

    return strcmp(key->rule, ds->rule) == 0 && g_strcmp0(key->id, ds->id) == 0;
}
/******************************************************************************/
LOCAL void arkime_detection_get_free(void *ptr)
{
    g_ptr_array_free((GPtrArray *)ptr, TRUE);
}
/******************************************************************************/
// detection.rule for rules, read from the session's detection array
LOCAL void *arkime_detection_getcb_rule(const ArkimeSession_t *session, int UNUSED(pos))
{
    if (!session->fields[detectionField])
        return NULL;

    const ArkimeFieldObjectHashStd_t *ohash = session->fields[detectionField]->ohash;
    const ArkimeFieldObject_t *object;

    GPtrArray *array = g_ptr_array_new();
    HASH_FORALL2(o_, *ohash, object) {
        g_ptr_array_add(array, ((ArkimeDetectionObject_t *)object->object)->rule);
    }

    arkime_free_later(array, (GDestroyNotify) arkime_detection_get_free);
    return array;
}
/******************************************************************************/
LOCAL void arkime_detection_session_fields(ArkimeSession_t *session, const ArkimeDetectionRule_t *rule, const char *id)
{
    if (!sessionFields || rule->noSession)
        return;

    // A repeat of the same rule and record adds nothing, stop before arkime_field_object_add counts its size again
    if (session->fields[detectionField]) {
        const ArkimeDetectionObject_t key = {.rule = (char *)rule->id, .id = (char *)id};
        const ArkimeFieldObject_t *found;
        HASH_FIND(o_, *(session->fields[detectionField]->ohash), &key, found);
        if (found)
            return;
    }

    // Rules on detection.rule run once per rule, so rules raising each other can't recurse
    gboolean seenRule = FALSE;
    if (session->fields[detectionField]) {
        const ArkimeFieldObject_t *object;
        HASH_FORALL2(o_, *(session->fields[detectionField]->ohash), object) {
            if (strcmp(((ArkimeDetectionObject_t *)object->object)->rule, rule->id) == 0) {
                seenRule = TRUE;
                break;
            }
        }
    }

    // One entry per rule and record, a rule can raise several records on a session
    ArkimeDetectionObject_t *ds = ARKIME_TYPE_ALLOC(ArkimeDetectionObject_t);
    ds->rule = g_strdup(rule->id);
    ds->id = g_strdup(id);
    ds->severity = rule->severity;

    ArkimeFieldObject_t *fobject = ARKIME_TYPE_ALLOC0(ArkimeFieldObject_t);
    fobject->object = ds;

    // js0n escapes a byte to at most 6
    if (!arkime_field_object_add(detectionField, session, fobject, (strlen(ds->rule) + (id ? strlen(id) : 0)) * 6 + 50)) {
        arkime_detection_object_free(fobject);
        return;
    }
    if (!seenRule)
        ARKIME_RULES_RUN_FIELD_SET(session, ruleField, rule->id);

    const char *tag = rule->tag;
    if (tag)
        arkime_session_add_tag(session, tag);
}
/******************************************************************************/
LOCAL uint64_t arkime_detection_session_ms(const ArkimeSession_t *session, int *usec)
{
    *usec = session->lastPacket.tv_usec;
    return (uint64_t)session->lastPacket.tv_sec * 1000 + session->lastPacket.tv_usec / 1000;
}
/******************************************************************************/
// Less severe detections only get part of each second, so a flood of them can't crowd out high ones.
// Not when reading files, they go much faster than wall time
LOCAL gboolean arkime_detection_rate_ok(int severity)
{
    if (!maxPerSecond || config.pcapReadOffline)
        return TRUE;
    const uint32_t now = time(NULL);
    const uint32_t limit = MAX(1, (uint64_t)maxPerSecond * (5 - severity) / 4);
    ARKIME_LOCK(rate);
    if (rateSecond != now) {
        rateSecond = now;
        rateCount = 0;
    }
    const gboolean ok = rateCount < limit;
    if (ok)
        rateCount++;
    ARKIME_UNLOCK(rate);
    if (ok)
        return TRUE;
    ARKIME_THREAD_INCR(statDropped);
    LOG_RATE(60, "WARNING - Over detectionsMaxPerSecond %u, dropping detections", maxPerSecond);
    return FALSE;
}
/******************************************************************************/
LOCAL char *arkime_detection_make_key(const ArkimeDetectionInfo_t *info, uint32_t windowStart, const ArkimeSession_t *session)
{
    const ArkimeDetectionRule_t *rule = info->rule;
    GChecksum *sum = g_checksum_new(G_CHECKSUM_SHA1);
    char       buf[100];

    g_checksum_update(sum, (guchar *)rule->id, strlen(rule->id));
    g_checksum_update(sum, (guchar *)"|", 1);
    switch (rule->scope) {
    case ARKIME_DETECTION_SCOPE_SESSION:
        // Only one node sees a session
        g_checksum_update(sum, (guchar *)config.nodeName, strlen(config.nodeName));
        g_checksum_update(sum, session->sessionId, session->sessionId[0]);
        snprintf(buf, sizeof(buf), "|%ld.%ld", (long)session->firstPacket.tv_sec, (long)session->firstPacket.tv_usec);
        g_checksum_update(sum, (guchar *)buf, strlen(buf));
        break;
    case ARKIME_DETECTION_SCOPE_SRC:
        g_checksum_update(sum, (guchar *)info->srcIp, strlen(info->srcIp));
        break;
    case ARKIME_DETECTION_SCOPE_DST:
        g_checksum_update(sum, (guchar *)info->dstIp, strlen(info->dstIp));
        break;
    case ARKIME_DETECTION_SCOPE_PAIR:
        g_checksum_update(sum, (guchar *)info->srcIp, strlen(info->srcIp));
        g_checksum_update(sum, (guchar *)">", 1);
        g_checksum_update(sum, (guchar *)info->dstIp, strlen(info->dstIp));
        break;
    }
    g_checksum_update(sum, (guchar *)"|", 1);
    if (info->identifierLen)
        g_checksum_update(sum, (guchar *)info->identifier, info->identifierLen);
    snprintf(buf, sizeof(buf), "|%u", windowStart);
    g_checksum_update(sum, (guchar *)buf, strlen(buf));

    char *key = g_strndup(g_checksum_get_string(sum), 24);
    g_checksum_free(sum);
    return key;
}
/******************************************************************************/
LOCAL void arkime_detection_output(ArkimeDetectionInfo_t *info, ArkimeDetectionGroup_t *group)
{
    const ArkimeDetectionRule_t *rule = info->rule;
    const gboolean toDb = dbOutput && rule->severity <= dbMinSeverity;
    const gboolean toFile = fileName && rule->severity <= fileMinSeverity;

    if (!toDb && !toFile)
        return;

    if (rule->scope == ARKIME_DETECTION_SCOPE_SESSION) {
        if (info->session->ipProtocol == IPPROTO_ICMP || info->session->ipProtocol == IPPROTO_ICMPV6)
            info->communityId = arkime_db_community_id_icmp(info->session);
        else if (arkime_detection_proto(info->session->ipProtocol))
            info->communityId = arkime_db_community_id(info->session);
    }

    // js0n escapes a byte to at most 6
    const int size = 8192 + info->evidenceLen + (info->msgLen + info->identifierLen) * 6 +
                     strlen(rule->ruleJson) + strlen(rule->eveMeta);
    char *buf = g_malloc(size);
    BSB   bsb;

    if (toDb || (toFile && !fileEve)) {
        BSB_INIT(bsb, buf, size);
        arkime_detection_ecs(&bsb, info);
        if (BSB_IS_ERROR(bsb)) {
            LOG_RATE(60, "ERROR - Detection %s record too long, dropping", rule->id);
        } else {
            if (toDb) {
                arkime_db_cluster_put("detections", info->id, buf, BSB_LENGTH(bsb));
                group->inDb = 1;
            }
            if (toFile && !fileEve) {
                BSB_EXPORT_u08(bsb, '\n');
                if (!BSB_IS_ERROR(bsb))
                    arkime_detection_file_write(buf, BSB_LENGTH(bsb));
            }
        }
    }

    if (toFile && fileEve) {
        BSB_INIT(bsb, buf, size);
        arkime_detection_eve(&bsb, info);
        BSB_EXPORT_u08(bsb, '\n');
        if (BSB_IS_ERROR(bsb))
            LOG_RATE(60, "ERROR - Detection %s eve line too long, dropping", rule->id);
        else
            arkime_detection_file_write(buf, BSB_LENGTH(bsb));
    }
    g_free(buf);
    g_free(info->communityId);
    info->communityId = NULL;
}
/******************************************************************************/
/* Raise a detection of rule on session.  The rule's scope picks what it is about and
 * its dedup group, identifier splits groups further, like zeek's $identifier.
 * Returns FALSE when it was dropped */
gboolean arkime_detection_add(ArkimeSession_t *session, int ruleNum, const char *msg, int msgLen, const ArkimeDetectionEvidence_t *ev, const char *identifier, int identifierLen)
{
    if (ruleNum < 0 || ruleNum >= ARKIME_THREAD_ATOMIC_LOAD(numRules) || !session)
        return FALSE;

    ArkimeDetectionInfo_t info;
    memset(&info, 0, sizeof(info));
    info.session = session;
    info.rule = ARKIME_THREAD_ATOMIC_LOAD(*arkime_detection_rule_slot(ruleNum));
    // Rules files turn off each of their rules instead, a detection can be raised by several
    if (info.rule->disabled && !info.rule->fromRules)
        return FALSE;
    if (info.rule->excepts) {
        const char *where = arkime_rules_tuning_excepted(info.rule->excepts, session);
        if (where) {
            ARKIME_THREAD_INCR(statExcepted);
            if (config.debug)
                LOG("Detection %s not raised, %s matches", info.rule->id, where);
            return FALSE;
        }
    }
    info.msg = msg ? msg : "";
    info.msgLen = msg ? (msgLen < 0 ? (int)strlen(msg) : msgLen) : 0;
    info.msgLen = MIN(info.msgLen, 4096);
    info.identifier = identifier;
    info.identifierLen = identifier ? (identifierLen < 0 ? (int)strlen(identifier) : identifierLen) : 0;
    info.identifierLen = MIN(info.identifierLen, 1024);
    if (ev && !BSB_IS_ERROR(ev->bsb) && ev->num) {
        // The closing brace is added here so the evidence can still be added to
        char *e = (char *)ev->buf;
        info.evidenceLen = BSB_LENGTH(ev->bsb);
        if (info.evidenceLen < (int)sizeof(ev->buf)) {
            e[info.evidenceLen++] = '}';
            info.evidence = e;
        } else {
            info.evidenceLen = 0;
        }
    }
    info.ms = arkime_detection_session_ms(session, &info.usec);

    const ArkimeDetectionRule_t *rule = info.rule;
    arkime_detection_ip(&session->addr1, info.srcIp, sizeof(info.srcIp));
    arkime_detection_ip(&session->addr2, info.dstIp, sizeof(info.dstIp));

    ArkimeDetectionGroup_t *group = NULL;

    if (rule->scope == ARKIME_DETECTION_SCOPE_SESSION) {
        ArkimeDetectionSession_t *ds = session->pluginData[pluginNum];
        const gboolean saved = ds == ARKIME_DETECTION_SAVED;
        if (saved)
            ds = NULL;
        const uint64_t hash = info.identifierLen ? arkime_siphash(hashKey, info.identifier, info.identifierLen) : 0;

        if (ds) {
            ArkimeDetectionGroup_t *same = NULL, *ruleGroup = NULL;
            for (guint i = 0; i < ds->groups->len; i++) {
                ArkimeDetectionGroup_t *g = g_ptr_array_index(ds->groups, i);
                if (g->rule != ruleNum)
                    continue;
                if (g->hash == hash) {
                    same = g;
                    break;
                }
                ruleGroup = g;
            }
            // Full, more identifiers of a rule are counted in one of its groups
            if (!same && ds->groups->len >= ARKIME_DETECTION_MAX_GROUPS)
                same = ruleGroup;
            if (same) {
                same->count++;
                same->lastMs = info.ms;
                ARKIME_THREAD_INCR(statSuppressed);
                arkime_detection_session_fields(session, rule, same->id);
                return TRUE;
            }
        }

        if (!arkime_detection_rate_ok(rule->severity)) {
            arkime_detection_session_fields(session, rule, NULL);
            return FALSE;
        }

        if (!ds && !saved) {
            ds = session->pluginData[pluginNum] = ARKIME_TYPE_ALLOC0(ArkimeDetectionSession_t);
            ds->groups = g_ptr_array_new();
        }
        group = ARKIME_TYPE_ALLOC0(ArkimeDetectionGroup_t);
        group->rule = ruleNum;
        group->hash = hash;
        group->count = 1;
        group->firstMs = group->lastMs = info.ms;
        group->id = arkime_detection_new_id(info.ms / 1000);
        group->key = arkime_detection_make_key(&info, 0, session);
        if (ds)
            g_ptr_array_add(ds->groups, group);

        info.id = group->id;
        info.key = group->key;
        ARKIME_THREAD_INCR(statCreated);
        arkime_detection_output(&info, group);
        arkime_detection_session_fields(session, rule, group->id);
        if (!ds)
            arkime_detection_group_free(group);
        return TRUE;
    }

    const uint32_t secs = info.ms / 1000;
    const uint32_t windowStart = rule->suppress ? secs - (secs % rule->suppress) : secs;
    char *key = arkime_detection_make_key(&info, windowStart, session);

    ARKIME_LOCK(groupHash);
    if (rule->suppress) {
        group = g_hash_table_lookup(groupHash, key);
        if (group) {
            group->count++;
            if (info.ms > group->lastMs)
                group->lastMs = info.ms;
            char *id = g_strdup(group->id);
            ARKIME_UNLOCK(groupHash);
            g_free(key);
            ARKIME_THREAD_INCR(statSuppressed);
            arkime_detection_session_fields(session, rule, id);
            g_free(id);
            return TRUE;
        }
    }

    if (!arkime_detection_rate_ok(rule->severity)) {
        ARKIME_UNLOCK(groupHash);
        g_free(key);
        arkime_detection_session_fields(session, rule, NULL);
        return FALSE;
    }

    group = ARKIME_TYPE_ALLOC0(ArkimeDetectionGroup_t);
    group->rule = ruleNum;
    group->count = 1;
    group->firstMs = group->lastMs = info.ms;
    group->windowEnd = windowStart + MAX(rule->suppress, 1);
    group->id = arkime_detection_new_id(secs);
    group->key = key;

    if (rule->suppress) {
        // Full, write out early the groups whose windows end within a minute of the soonest, then any.
        // A hundredth of the table at a time, so the scans are rare even when it is large
        if (g_hash_table_size(groupHash) >= maxGroups) {
            GHashTableIter iter;
            gpointer       gkey, gvalue;
            const uint32_t evict = MAX(100, maxGroups / 100);
            uint32_t       removed = 0;
            uint32_t       soonest = UINT32_MAX;
            g_hash_table_iter_init(&iter, groupHash);
            while (g_hash_table_iter_next(&iter, &gkey, &gvalue)) {
                soonest = MIN(soonest, ((ArkimeDetectionGroup_t *)gvalue)->windowEnd);
            }
            for (int pass = 0; pass < 2 && removed < evict; pass++) {
                g_hash_table_iter_init(&iter, groupHash);
                while (removed < evict && g_hash_table_iter_next(&iter, &gkey, &gvalue)) {
                    if (pass == 0 && ((ArkimeDetectionGroup_t *)gvalue)->windowEnd > soonest + 60)
                        continue;
                    arkime_detection_db_update(gvalue);
                    arkime_detection_group_free(gvalue);
                    g_hash_table_iter_remove(&iter);
                    removed++;
                }
            }
            LOG_RATE(60, "WARNING - Over detectionsMaxGroups %u, ending some dedup windows early", maxGroups);
        }
        g_hash_table_insert(groupHash, group->key, group);
    }

    info.id = group->id;
    info.key = group->key;
    char *id = g_strdup(group->id);
    ARKIME_THREAD_INCR(statCreated);
    arkime_detection_output(&info, group);
    ARKIME_UNLOCK(groupHash);

    if (!rule->suppress)
        arkime_detection_group_free(group);

    arkime_detection_session_fields(session, rule, id);
    g_free(id);
    return TRUE;
}
/******************************************************************************/
// Called after every plugin and script save, so their detections are grouped too
void arkime_detection_session_save(ArkimeSession_t *session, int final)
{
    if (!final || pluginNum < 0 || !session->pluginData)
        return;
    ArkimeDetectionSession_t *ds = session->pluginData[pluginNum];
    if (ds == ARKIME_DETECTION_SAVED)
        return;

    session->pluginData[pluginNum] = ARKIME_DETECTION_SAVED;
    if (!ds)
        return;
    for (guint i = 0; i < ds->groups->len; i++) {
        ArkimeDetectionGroup_t *group = g_ptr_array_index(ds->groups, i);
        arkime_detection_db_update(group);
        arkime_detection_group_free(group);
    }
    g_ptr_array_free(ds->groups, TRUE);
    ARKIME_TYPE_FREE(ArkimeDetectionSession_t, ds);
}
/******************************************************************************/
// The newest packet time any packet thread has seen, the dedup windows run on packet time
LOCAL uint32_t arkime_detection_now()
{
    uint32_t now = 0;
    for (int t = 0; t < config.packetThreads; t++) {
        if ((uint32_t)arkimeThreadData[t].lastPacketSecs > now)
            now = arkimeThreadData[t].lastPacketSecs;
    }
    if (!config.pcapReadOffline) {
        const uint32_t wall = time(NULL);
        if (wall > now)
            now = wall;
    }
    return now;
}
/******************************************************************************/
LOCAL int arkime_detection_groups_flush(gboolean all)
{
    const uint32_t now = arkime_detection_now();
    int            updates = 0;

    ARKIME_LOCK(groupHash);
    GHashTableIter iter;
    gpointer       key, value;
    g_hash_table_iter_init(&iter, groupHash);
    while (g_hash_table_iter_next(&iter, &key, &value)) {
        ArkimeDetectionGroup_t *group = value;
        if (all || group->windowEnd <= now) {
            updates += arkime_detection_db_update(group);
            arkime_detection_group_free(group);
            g_hash_table_iter_remove(&iter);
        }
    }
    ARKIME_UNLOCK(groupHash);
    return updates;
}
/******************************************************************************/
// Once the sessions are done write the last counts while the main loop can still send them,
// another round lets the db wait for them
LOCAL int arkime_detection_can_quit()
{
    return arkime_detection_groups_flush(TRUE);
}
/******************************************************************************/
// After every init so it runs behind the packet and session can quits
LOCAL gboolean arkime_detection_add_can_quit(gpointer UNUSED(uw))
{
    arkime_add_can_quit(arkime_detection_can_quit, "detections");
    return G_SOURCE_REMOVE;
}
/******************************************************************************/
LOCAL gboolean arkime_detection_timer(gpointer UNUSED(uw))
{
    arkime_detection_groups_flush(FALSE);

    if (fileName) {
        ARKIME_LOCK(file);
        if (fileFp) {
            struct stat st;
            if (fileRotateSeconds && time(NULL) - fileOpenTime >= fileRotateSeconds) {
                arkime_detection_file_rotate();
            } else if (stat(fileName, &st) != 0 || st.st_ino != fileIno) {
                // Moved or removed by something like logrotate
                fclose(fileFp);
                fileFp = NULL;
            } else {
                fflush(fileFp);
            }
        }
        ARKIME_UNLOCK(file);
    }
    return G_SOURCE_CONTINUE;
}
/******************************************************************************/
/* Counters shared by every packet thread, like the tables a zeek script keeps
 * with &create_expire. A key counts what was added in the last window seconds of
 * packet time, kept in COUNTER_BUCKETS buckets so the window slides a bucket at a time.
 */
#define COUNTER_BUCKETS 10

typedef struct {
    GHashTable *values;                     // value hash -> the bucket it was last added in
    uint64_t    bucket;                     // the newest bucket, counts[bucket % COUNTER_BUCKETS]
    uint32_t    counts[COUNTER_BUCKETS];
    uint32_t    total;                      // the sum of counts
} ArkimeCounterEntry_t;

typedef struct {
    char       *name;
    uint64_t    bucketMs;
    uint32_t    maxKeys;
    uint32_t    maxValues;
    uint64_t    sweptBucket;
    GHashTable *keys;
    ARKIME_LOCK_EXTERN(lock);
} ArkimeCounter_t;

// Keys are bytes, an address can have zeros in it
typedef struct {
    uint32_t len;
    char     data[];
} ArkimeCounterKey_t;

#define ARKIME_COUNTERS_MAX 256
LOCAL ArkimeCounter_t counters[ARKIME_COUNTERS_MAX];
LOCAL int             numCounters;
LOCAL ARKIME_LOCK_DEFINE(counters);

LOCAL guint arkime_counter_key_hash(gconstpointer key)
{
    const ArkimeCounterKey_t *k = key;
    return arkime_string_hash_keyed_len(k->data, k->len);
}
/******************************************************************************/
LOCAL gboolean arkime_counter_key_equal(gconstpointer a, gconstpointer b)
{
    const ArkimeCounterKey_t *ka = a, *kb = b;
    return ka->len == kb->len && memcmp(ka->data, kb->data, ka->len) == 0;
}
/******************************************************************************/
LOCAL void arkime_counter_entry_free(gpointer data)
{
    ArkimeCounterEntry_t *entry = data;
    if (entry->values)
        g_hash_table_destroy(entry->values);
    ARKIME_TYPE_FREE(ArkimeCounterEntry_t, entry);
}
/******************************************************************************/
int arkime_counter_define(const char *name, int windowSeconds, int maxKeys)
{
    ARKIME_LOCK(counters);
    for (int i = 0; i < numCounters; i++) {
        if (strcmp(counters[i].name, name) == 0) {
            ARKIME_UNLOCK(counters);
            return i;
        }
    }
    if (numCounters >= ARKIME_COUNTERS_MAX)
        LOGEXIT("ERROR - Too many counters, the max is %d", ARKIME_COUNTERS_MAX);

    ArkimeCounter_t *counter = &counters[numCounters];
    counter->name = g_strdup(name);
    counter->bucketMs = (uint64_t)MAX(windowSeconds, 1) * 1000 / COUNTER_BUCKETS;
    counter->maxKeys = maxKeys > 0 ? maxKeys : 100000;
    counter->maxValues = 10000;
    counter->keys = g_hash_table_new_full(arkime_counter_key_hash, arkime_counter_key_equal, g_free, arkime_counter_entry_free);
    ARKIME_LOCK_INIT(counter->lock);
    // Packet threads read numCounters without the lock, the counter is set up before it is counted
    const int id = numCounters;
    ARKIME_THREAD_ATOMIC_STORE(numCounters, id + 1);
    ARKIME_UNLOCK(counters);
    return id;
}
/******************************************************************************/
LOCAL gboolean arkime_counter_value_expired(gpointer UNUSED(key), gpointer value, gpointer user_data)
{
    return GPOINTER_TO_SIZE(value) + COUNTER_BUCKETS <= *(uint64_t *)user_data;
}
/******************************************************************************/
// Nothing of the entry is in the window that ends at the bucket
LOCAL gboolean arkime_counter_expired(gpointer UNUSED(key), gpointer value, gpointer user_data)
{
    return ((ArkimeCounterEntry_t *)value)->bucket + COUNTER_BUCKETS <= *(uint64_t *)user_data;
}
/******************************************************************************/
// Called with the counter locked, the bucket to add to is entry->bucket
LOCAL ArkimeCounterEntry_t *arkime_counter_entry(ArkimeCounter_t *counter, const ArkimeSession_t *session, const char *key, int keyLen)
{
    const uint64_t ms = (uint64_t)session->lastPacket.tv_sec * 1000 + session->lastPacket.tv_usec / 1000;
    const uint64_t bucket = ms / counter->bucketMs;

    char                kbuf[sizeof(ArkimeCounterKey_t) + 256];
    ArkimeCounterKey_t *k = keyLen <= 256 ? (ArkimeCounterKey_t *)kbuf : g_malloc(sizeof(ArkimeCounterKey_t) + keyLen);
    k->len = keyLen;
    memcpy(k->data, key, keyLen);

    ArkimeCounterEntry_t *entry = g_hash_table_lookup(counter->keys, k);
    if (!entry) {
        if (g_hash_table_size(counter->keys) >= counter->maxKeys) {
            // Keys only expire as the window moves, so once a bucket is enough
            if (counter->sweptBucket != bucket) {
                counter->sweptBucket = bucket;
                g_hash_table_foreach_remove(counter->keys, arkime_counter_expired, (gpointer)&bucket);
            }
            // Still full, make room rather than give the new key a count of 0.  Drop the
            // smallest of a few so a flood of new keys doesn't evict one that is counting up.
            if (g_hash_table_size(counter->keys) >= counter->maxKeys) {
                GHashTableIter        iter;
                gpointer              ikey, ivalue, minKey = NULL;
                uint32_t              min = 0;
                g_hash_table_iter_init(&iter, counter->keys);
                for (int i = 0; i < 8 && g_hash_table_iter_next(&iter, &ikey, &ivalue); i++) {
                    const uint32_t sum = ((ArkimeCounterEntry_t *)ivalue)->total;
                    if (!minKey || sum < min) {
                        min = sum;
                        minKey = ikey;
                    }
                }
                if (minKey)
                    g_hash_table_remove(counter->keys, minKey);
                LOG_RATE(60, "WARNING - Counter %s is full with %u keys", counter->name, counter->maxKeys);
            }
        }
        entry = ARKIME_TYPE_ALLOC0(ArkimeCounterEntry_t);
        entry->bucket = bucket;
        if ((char *)k == kbuf) {
            k = g_malloc(sizeof(ArkimeCounterKey_t) + keyLen);
            memcpy(k, kbuf, sizeof(ArkimeCounterKey_t) + keyLen);
        }
        g_hash_table_insert(counter->keys, k, entry);
        k = (ArkimeCounterKey_t *)kbuf;
    } else if (bucket > entry->bucket) {
        // Empty the buckets the window slid past, an older packet still counts in the newest one
        for (uint64_t b = entry->bucket + 1; b <= bucket && b <= entry->bucket + COUNTER_BUCKETS; b++) {
            entry->total -= entry->counts[b % COUNTER_BUCKETS];
            entry->counts[b % COUNTER_BUCKETS] = 0;
        }
        entry->bucket = bucket;
        if (entry->values)
            g_hash_table_foreach_remove(entry->values, arkime_counter_value_expired, &entry->bucket);
    }
    if ((char *)k != kbuf)
        g_free(k);
    return entry;
}
/******************************************************************************/
// Add inc to key and return its count in the window
uint32_t arkime_counter_add(int id, const ArkimeSession_t *session, const char *key, int keyLen, uint32_t inc)
{
    if (id < 0 || id >= ARKIME_THREAD_ATOMIC_LOAD(numCounters))
        return 0;
    ArkimeCounter_t *counter = &counters[id];
    if (keyLen < 0)
        keyLen = strlen(key);

    ARKIME_LOCK(counter->lock);
    ArkimeCounterEntry_t *entry = arkime_counter_entry(counter, session, key, keyLen);
    entry->counts[entry->bucket % COUNTER_BUCKETS] += inc;
    entry->total += inc;
    const uint32_t count = entry->total;
    ARKIME_UNLOCK(counter->lock);
    return count;
}
/******************************************************************************/
// Add value to key and return how many different values key has in the window.  Each value
// counts in the bucket it was last added in.
uint32_t arkime_counter_add_unique(int id, const ArkimeSession_t *session, const char *key, int keyLen, const char *value, int valueLen)
{
    if (id < 0 || id >= ARKIME_THREAD_ATOMIC_LOAD(numCounters))
        return 0;
    ArkimeCounter_t *counter = &counters[id];
    if (keyLen < 0)
        keyLen = strlen(key);
    if (valueLen < 0)
        valueLen = strlen(value);

    ARKIME_LOCK(counter->lock);
    ArkimeCounterEntry_t *entry = arkime_counter_entry(counter, session, key, keyLen);
    if (!entry->values)
        entry->values = g_hash_table_new(g_direct_hash, g_direct_equal);

    // A keyed hash of each value, kept in the pointer so it costs nothing extra
    const gpointer hash = GSIZE_TO_POINTER(arkime_siphash(hashKey, value, valueLen) | 1);
    gpointer       last;
    if (g_hash_table_lookup_extended(entry->values, hash, NULL, &last)) {
        const uint64_t lastBucket = GPOINTER_TO_SIZE(last);
        if (lastBucket + COUNTER_BUCKETS > entry->bucket && entry->counts[lastBucket % COUNTER_BUCKETS] > 0) {
            entry->counts[lastBucket % COUNTER_BUCKETS]--;
            entry->total--;
        }
        g_hash_table_insert(entry->values, hash, GSIZE_TO_POINTER(entry->bucket));
        entry->counts[entry->bucket % COUNTER_BUCKETS]++;
        entry->total++;
    } else {
        if (g_hash_table_size(entry->values) >= counter->maxValues)
            g_hash_table_foreach_remove(entry->values, arkime_counter_value_expired, &entry->bucket);
        if (g_hash_table_size(entry->values) < counter->maxValues) {
            g_hash_table_insert(entry->values, hash, GSIZE_TO_POINTER(entry->bucket));
            entry->counts[entry->bucket % COUNTER_BUCKETS]++;
            entry->total++;
        }
    }
    const uint32_t count = entry->total;
    ARKIME_UNLOCK(counter->lock);
    return count;
}
/******************************************************************************/
// Everything that loads at startup has, later rule mistakes are skipped instead of exiting
LOCAL gboolean arkime_detection_running(gpointer UNUSED(user_data))
{
    rulesRunning = TRUE;
    return G_SOURCE_REMOVE;
}
/******************************************************************************/
void arkime_detections_init()
{
    sessionFields = arkime_config_boolean(NULL, "detectionsSessionFields", TRUE);
    dbOutput = arkime_config_boolean(NULL, "detectionsDb", TRUE);
    gboolean schemaOff = FALSE;
    if (dbOutput && arkimeClusterDbVersion < 0) {
        LOG("WARNING - Couldn't read the database schema version, saving detections to it anyway");
    } else if (dbOutput && arkimeClusterDbVersion > 0 && arkimeClusterDbVersion < ARKIME_DETECTIONS_DB_VERSION) {
        LOG("WARNING - Not saving detections to the database, it needs schema %d, run \"db/db.pl host:port upgrade\" and restart capture",
            ARKIME_DETECTIONS_DB_VERSION);
        dbOutput = FALSE;
        schemaOff = TRUE;
    }
    maxPerSecond = arkime_config_int(NULL, "detectionsMaxPerSecond", 500, 0, 1000000);
    maxGroups = arkime_config_int(NULL, "detectionsMaxGroups", 100000, 100, 10000000);

    char *str = arkime_config_str(NULL, "detectionsDbMinSeverity", "info");
    dbMinSeverity = arkime_detection_severity(str);
    if (!dbMinSeverity)
        CONFIGEXIT("detectionsDbMinSeverity '%s' isn't high, medium, low or info", str);
    g_free(str);

    str = arkime_config_str(NULL, "detectionsFileMinSeverity", "info");
    fileMinSeverity = arkime_detection_severity(str);
    if (!fileMinSeverity)
        CONFIGEXIT("detectionsFileMinSeverity '%s' isn't high, medium, low or info", str);
    g_free(str);

    fileName = arkime_config_str(NULL, "detectionsFile", NULL);
    if (fileName && !*fileName) {
        g_free(fileName);
        fileName = NULL;
    }
    // Nothing to link the sessions to
    if (schemaOff && !fileName)
        sessionFields = FALSE;
    str = arkime_config_str(NULL, "detectionsFileFormat", "eve");
    if (strcmp(str, "eve") == 0)
        fileEve = TRUE;
    else if (strcmp(str, "ecs") == 0)
        fileEve = FALSE;
    else
        CONFIGEXIT("detectionsFileFormat '%s' must be eve or ecs", str);
    g_free(str);
    fileRotateSeconds = arkime_config_int(NULL, "detectionsFileRotateSeconds", 0, 0, 0x7fffffff);

    groupHash = g_hash_table_new(g_str_hash, g_str_equal);

    detectionField = arkime_field_object_register("detection", "Detections raised on this session",
                                                  arkime_detection_object_save, arkime_detection_object_free,
                                                  arkime_detection_object_hash, arkime_detection_object_cmp);

    arkime_field_define("detection", "integer",
                        "detection.cnt", "Count", "detectionCnt",
                        "Count of rules that raised a detection on this session",
                        0, ARKIME_FIELD_FLAG_FAKE,
                        (char *)NULL);

    arkime_field_define("detection", "termfield",
                        "detection.id", "ID", "detection.id",
                        "Ids of the detection records raised on this session",
                        0, ARKIME_FIELD_FLAG_FAKE,
                        (char *)NULL);

    arkime_field_define("detection", "termfield",
                        "detection.rule", "Rule", "detection.rule",
                        "Rules that raised a detection on this session",
                        0, ARKIME_FIELD_FLAG_FAKE,
                        (char *)NULL);

    ruleField = arkime_field_by_exp_add_internal("detection.rule", ARKIME_FIELD_TYPE_STR_ARRAY, arkime_detection_getcb_rule, NULL);
    arkime_field_internal_sets_rules(ruleField);

    arkime_field_define("detection", "integer",
                        "detection.severity", "Severity", "detection.severity",
                        "Severity of each rule's detection on this session, 1 high, 2 medium, 3 low, 4 info",
                        0, ARKIME_FIELD_FLAG_FAKE,
                        (char *)NULL);

    pluginNum = arkime_plugins_register("detections", TRUE);

    g_timeout_add_seconds(1, arkime_detection_timer, NULL);
    g_idle_add(arkime_detection_add_can_quit, NULL);
    g_idle_add(arkime_detection_running, NULL);
}
/******************************************************************************/
/* detectionsDir loaders. Code that loads a kind of detectionsDir file, like a plugin for
 * another rules format, registers its suffixes. Each file goes to the first loader for its
 * suffix whose claim takes it, a NULL claim takes them all, so loaders can share a suffix and
 * a claim can say a file isn't its kind. A file disableDetections names, or that an earlier
 * detectionsDir has a file of the same name for, goes to none. Each load gets the files it
 * won, NULL terminated and maybe none, at start, when they change and when the detection
 * tuning changes. A claim runs on every change, for every loader of the suffix, so keep it quick.
 */
typedef struct {
    char                        *desc;
    char                        *suffixes;
    char                       **suffixList;
    ArkimeDetectionsDirClaim_cb  claim;
    ArkimeDetectionsDirLoad_cb   load;
    gpointer                     uw;
    char                       **files;      // the monitor's last list, before skips and claims
} ArkimeDetectionsDirLoader_t;

LOCAL GPtrArray                 *dirLoaders;
LOCAL char                     **dirDisabled;
LOCAL char                     **dirOthers;   // the yara and detection tuning files, loaded by their own code
LOCAL gboolean                   dirStarted;

/******************************************************************************/
// A path with its directory resolved, so two names for one file compare the same
LOCAL char *arkime_detections_dir_canon(const char *path)
{
    char *pathDir = g_path_get_dirname(path);
    char *dir = realpath(pathDir, NULL);
    g_free(pathDir);
    if (!dir)
        return g_strdup(path);
    char *base = g_path_get_basename(path);
    char *canon = g_build_filename(dir, base, NULL);
    free(dir);
    g_free(base);
    return canon;
}
/******************************************************************************/
// The yara file or a detection tuning file in a detectionsDir isn't a loader's, whatever its name
LOCAL gboolean arkime_detections_dir_other(const char *path)
{
    if (!dirOthers) {
        GPtrArray *others = g_ptr_array_new();
        if (config.yara)
            g_ptr_array_add(others, arkime_detections_dir_canon(config.yara));
        char **tuning = arkime_config_str_list(NULL, "detectionsTuning", CONFIG_PREFIX "/etc/detections.tuning.yml");
        for (int t = 0; tuning && tuning[t]; t++) {
            if (*tuning[t])
                g_ptr_array_add(others, arkime_detections_dir_canon(tuning[t]));
        }
        g_strfreev(tuning);
        g_ptr_array_add(others, NULL);
        dirOthers = (char **)g_ptr_array_free(others, FALSE);
    }

    char    *canon = arkime_detections_dir_canon(path);
    gboolean other = g_strv_contains((const gchar * const *)dirOthers, canon);
    g_free(canon);
    return other;
}

/******************************************************************************/
// A detectionsDir file that disableDetections names, or that an earlier detectionsDir has a
// file of the same name for, like the scripts the first one with a name wins
gboolean arkime_detections_dir_skip(const char *path)
{
    const char *base = strrchr(path, '/');
    if (!base)
        return FALSE;
    if (!dirDisabled)
        dirDisabled = arkime_config_str_list(NULL, "disableDetections", "");

    char    *pathDir = g_path_get_dirname(path);
    char    *dir = realpath(pathDir, NULL);
    gboolean skip = FALSE;
    g_free(pathDir);
    if (!dir)
        return FALSE;
    for (int d = 0; config.detectionsDir && config.detectionsDir[d]; d++) {
        char *entry = realpath(config.detectionsDir[d], NULL);
        const gboolean here = entry && strcmp(dir, entry) == 0;
        free(entry);
        if (!here)
            continue;

        skip = g_strv_contains((const gchar * const *)dirDisabled, base + 1);
        for (int e = 0; !skip && e < d; e++) {
            char *earlier = g_build_filename(config.detectionsDir[e], base + 1, NULL);
            skip = g_file_test(earlier, G_FILE_TEST_EXISTS);
            g_free(earlier);
        }
        break;
    }
    free(dir);
    return skip;
}
/******************************************************************************/
LOCAL gboolean arkime_detections_dir_suffix(const ArkimeDetectionsDirLoader_t *loader, const char *path)
{
    for (int s = 0; loader->suffixList[s]; s++) {
        if (loader->suffixList[s][0] && g_str_has_suffix(path, loader->suffixList[s]))
            return TRUE;
    }
    return FALSE;
}
/******************************************************************************/
// A loader's monitor changed or the tuning did, hand it the files it wins
LOCAL void arkime_detections_dir_files(char **names, gpointer uw)
{
    ArkimeDetectionsDirLoader_t *loader = uw;
    if (names != loader->files) {
        char **old = loader->files;
        loader->files = g_strdupv(names);
        g_strfreev(old);
    }

    GPtrArray *mine = g_ptr_array_new();
    for (int i = 0; loader->files && loader->files[i]; i++) {
        const char *path = loader->files[i];
        if (arkime_detections_dir_skip(path)) {
            if (config.debug)
                LOG("Skipping %s since disabled or overridden", path);
            continue;
        }
        if (arkime_detections_dir_other(path)) {
            if (config.debug)
                LOG("Skipping %s since it is the yara or a detection tuning file", path);
            continue;
        }

        const ArkimeDetectionsDirLoader_t *first = NULL, *owner = NULL;
        for (guint l = 0; l < dirLoaders->len && !owner; l++) {
            const ArkimeDetectionsDirLoader_t *other = g_ptr_array_index(dirLoaders, l);
            if (!arkime_detections_dir_suffix(other, path))
                continue;
            if (!first)
                first = other;
            if (!other->claim || other->claim(path, other->uw))
                owner = other;
        }
        if (owner == loader)
            g_ptr_array_add(mine, (gpointer)path);
        else if (!owner && first == loader)
            LOG("WARNING - Not loading %s, no detectionsDir loader took it", path);
    }
    g_ptr_array_add(mine, NULL);
    loader->load((char **)mine->pdata, loader->uw);
    g_ptr_array_free(mine, TRUE);
}
/******************************************************************************/
void arkime_detections_dir_register(const char *desc, const char *suffixes, ArkimeDetectionsDirClaim_cb claim, ArkimeDetectionsDirLoad_cb load, gpointer uw)
{
    if (dirStarted)
        LOGEXIT("ERROR - '%s' registered after the detectionsDir files loaded, register from a plugin's init", desc);

    ArkimeDetectionsDirLoader_t *loader = ARKIME_TYPE_ALLOC0(ArkimeDetectionsDirLoader_t);
    loader->desc = g_strdup(desc);
    loader->suffixes = g_strdup(suffixes);
    loader->suffixList = g_strsplit(suffixes, ";", 0);
    loader->claim = claim;
    loader->load = load;
    loader->uw = uw;

    // The script loader leaves these files to us, a suffix it or the rules files use exits
    for (int s = 0; loader->suffixList[s]; s++) {
        if (loader->suffixList[s][0])
            arkime_register_load_extension_dir(g_intern_string(loader->suffixList[s]));
    }

    if (!dirLoaders)
        dirLoaders = g_ptr_array_new();
    g_ptr_array_add(dirLoaders, loader);
}
/******************************************************************************/
// After the tuning loads, so loaders see it
void arkime_detections_dir_start()
{
    if (dirStarted)
        return;
    dirStarted = TRUE;
    if (!dirLoaders)
        return;

    GPtrArray *dirs = g_ptr_array_new();
    for (int d = 0; config.detectionsDir && config.detectionsDir[d]; d++) {
        if (g_file_test(config.detectionsDir[d], G_FILE_TEST_IS_DIR))
            g_ptr_array_add(dirs, config.detectionsDir[d]);
    }
    g_ptr_array_add(dirs, NULL);

    for (guint l = 0; l < dirLoaders->len; l++) {
        ArkimeDetectionsDirLoader_t *loader = g_ptr_array_index(dirLoaders, l);
        if (dirs->len > 1) {
            arkime_config_monitor_dir_files(loader->desc, (char **)dirs->pdata, loader->suffixes, arkime_detections_dir_files, loader);
        } else {
            char *none[] = {NULL};
            arkime_detections_dir_files(none, loader);
        }
    }
    g_ptr_array_free(dirs, TRUE);
}
/******************************************************************************/
// The detection tuning changed, every loader loads its files again
void arkime_detections_dir_reload()
{
    if (!dirStarted || !dirLoaders)
        return;
    for (guint l = 0; l < dirLoaders->len; l++) {
        ArkimeDetectionsDirLoader_t *loader = g_ptr_array_index(dirLoaders, l);
        if (loader->files)
            arkime_detections_dir_files(loader->files, loader);
    }
}
/******************************************************************************/
LOCAL void arkime_detections_dir_exit()
{
    for (guint l = 0; dirLoaders && l < dirLoaders->len; l++) {
        ArkimeDetectionsDirLoader_t *loader = g_ptr_array_index(dirLoaders, l);
        g_free(loader->desc);
        g_free(loader->suffixes);
        g_strfreev(loader->suffixList);
        g_strfreev(loader->files);
        ARKIME_TYPE_FREE(ArkimeDetectionsDirLoader_t, loader);
    }
    if (dirLoaders)
        g_ptr_array_free(dirLoaders, TRUE);
    dirLoaders = NULL;
    g_strfreev(dirDisabled);
    dirDisabled = NULL;
    g_strfreev(dirOthers);
    dirOthers = NULL;
}
/******************************************************************************/
void arkime_detections_exit()
{
    arkime_detections_dir_exit();
    if (tuning && tuningFree)
        tuningFree(tuning);
    tuning = NULL;
    g_free(loadingFile);
    for (int i = 0; i < numCounters; i++) {
        g_hash_table_destroy(counters[i].keys);
        g_free(counters[i].name);
    }
    numCounters = 0;
    if (!groupHash)
        return;
    arkime_detection_groups_flush(TRUE);

    if (fileName) {
        ARKIME_LOCK(file);
        if (fileFp) {
            fclose(fileFp);
            fileFp = NULL;
        }
        ARKIME_UNLOCK(file);
    }

    if (config.debug || statDropped)
        LOG("Detections %" PRIu64 " created, %" PRIu64 " suppressed, %" PRIu64 " excepted, %" PRIu64 " dropped", statCreated, statSuppressed, statExcepted, statDropped);
}
