/******************************************************************************/
/* rules.c  -- Functions dealing with rules files
 *
 * Copyright 2012-2017 AOL Inc. All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 */
#include "arkimeconfig.h"
#include "arkime.h"
#include <stdarg.h>
#include <arpa/inet.h>
#include <sys/stat.h>
#include "yaml.h"
#include "patricia.h"
#include "pcap.h"

/******************************************************************************/
extern ArkimeConfig_t        config;

//#define RULES_DEBUG 1

#ifdef RULES_DEBUG
LOCAL char *yaml_names[] = {
    "YAML_NO_EVENT",
    "YAML_STREAM_START_EVENT",
    "YAML_STREAM_END_EVENT",
    "YAML_DOCUMENT_START_EVENT",
    "YAML_DOCUMENT_END_EVENT",
    "YAML_ALIAS_EVENT",
    "YAML_SCALAR_EVENT",
    "YAML_SEQUENCE_START_EVENT",
    "YAML_SEQUENCE_END_EVENT",
    "YAML_MAPPING_START_EVENT",
    "YAML_MAPPING_END_EVENT"
};
#endif


#define YAML_NODE_SEQUENCE_VALUE GINT_TO_POINTER(1)
typedef struct {
    char      *key;
    char      *value;
    GPtrArray *values;
} YamlNode_t;

#define ARKIME_SAVE_FLAG_MIDDLE 0x01
#define ARKIME_SAVE_FLAG_FINAL  0x02
#define ARKIME_SAVE_FLAG_BOTH   0x03

typedef struct {
    char                *filename;
    char                *name;
    char                *bpf;                        // String version of bpf
    struct bpf_program  *bpfp[ARKIME_DLT_MAX];       // Per-DLT compiled bpf; atomic pointers, rebuilt on recompile, old defer-freed
    ArkimeFieldOps_t     ops;                        // Ops to run on match
    ArkimeRulesV2Prog_t *prog;                       // Compiled expression or fields:, NULL for bpf rules
    char                *detectMessage;
    int                  detection;                  // detect: rule + 1, 0 for none
    uint8_t              saveFlags;                  // When to save for beforeSave
    uint8_t              log;                        // should we log or not
    uint8_t              setRule;                    // This is a set rule type
    // Every packet thread increments it, so it gets its own line away from the fields they read
    ARKIME_CACHE_ALIGN uint64_t matched;
} ArkimeRule_t;

/* All the information about the rules.  To support reloading while running
 * there can be multiple info variables.
 * current - has the ones that the packetThreads are using
 * loading - has the ones that the main thread is loading into
 *
 * The fields* elements are a mapping from ALL possible values to rules with those values.
 * Used by the fieldset rule type.  This allows us on field setting to find just the rules
 * that we need to eval.
 */
typedef struct {
    uint32_t               min;
    uint32_t               max;
    GArray                *rules;
} ArkimeRulesGuardRange_t;

// The rules of a stage that can only match some ips or ports, by number in rules[type].
// [0] is the src side, [1] the dst side.
typedef struct {
    patricia_tree_t       *tree4[2];   // data is a GArray of rule numbers
    patricia_tree_t       *tree6[2];
    GHashTable            *ports[2];   // port -> GArray of rule numbers
    GArray                *ranges[2];  // ArkimeRulesGuardRange_t
    GArray                *always;     // rule numbers without guards, in order
    int                    guarded;
} ArkimeRulesGuards_t;

// One head, tail or contains string, found through a 4 byte gram of it
typedef struct {
    const uint8_t         *key;      // fieldsMatch key: type, len, string
    GPtrArray             *rules;
    int                    off;      // where the gram starts in the string
} ArkimeRulesLit_t;

typedef struct {
    uint64_t               filter[1024];  // gram hash bits, most value positions stop here
    GHashTable            *grams;         // gram -> GPtrArray of ArkimeRulesLit_t
    GPtrArray             *shorts;        // shorter than a gram, checked one by one
    ArkimeRulesLit_t      *lits;
} ArkimeRulesLits_t;

/* The rules many share a value of a field under, found when it is set through
 * the session's other values instead, by the indexes those values use */
typedef struct {
    GHashTable            *rules;      // found through their string fields, a set
    int16_t                fields[8];  // those string fields
    int                    nfields;
    patricia_tree_t       *tree4[2];   // found by ip.src [0] or ip.dst [1], data is a GPtrArray
    patricia_tree_t       *tree6[2];
    GHashTable            *ports[2];   // port.src [0] or port.dst [1] -> GPtrArray
} ArkimeRulesDefer_t;

#define ARKIME_RULES_DEFER_MIN 32

// While building the deferred rules, the fields each rule was moved out of the values of,
// and the fields whose values it must stay in because a deferral finds it by them
typedef struct {
    GHashTable *removed;    // rule -> GArray of int
    GHashTable *relied;     // rule -> GArray of int
} ArkimeRulesDeferState_t;
LOCAL void arkime_rules_defer_build(int pos, ArkimeRulesDeferState_t *state);

typedef struct {
    GHashTable            *fieldsHash[ARKIME_FIELDS_MAX];
    patricia_tree_t       *fieldsTree4[ARKIME_FIELDS_MAX];
    patricia_tree_t       *fieldsTree6[ARKIME_FIELDS_MAX];
    GHashTable            *fieldsMatch[ARKIME_FIELDS_MAX];
    ArkimeRulesLits_t     *fieldsLits[ARKIME_FIELDS_MAX];  // the string keys of fieldsMatch
    GHashTable            *fieldsDefer[ARKIME_FIELDS_MAX]; // fieldsHash value -> ArkimeRulesDefer_t
    GPtrArray             *fieldsAny[ARKIME_FIELDS_MAX];   // expression rules to check on any new value

    GPtrArray             *rules[ARKIME_RULE_TYPE_NUM];
    ArkimeRulesGuards_t   *guards[ARKIME_RULE_TYPE_NUM];  // sessionSetup, afterClassify and beforeSave
} ArkimeRulesInfo_t;

LOCAL ArkimeRulesInfo_t   *current;   // Packet threads load it once per call, a reload swaps it and frees the old later
LOCAL ArkimeRulesInfo_t    loading;
LOCAL char               **rulesFiles;
LOCAL char               **rulesLoaded;    // The files the last load read, a shortcut change loads them again

extern ArkimeFileInfo_t    fileInfo[256];

#define ARKIME_RULES_STR_MATCH_HEAD      1
#define ARKIME_RULES_STR_MATCH_TAIL      2
#define ARKIME_RULES_STR_MATCH_CONTAINS  3
#define ARKIME_RULES_STR_MATCH_NOCASE    0x80

typedef union {
    struct {
        uint32_t      min;
        uint32_t      max;
    };
    uint64_t        num;
} ArkimeRuleIntMatch_t;

LOCAL int srcPortField;
LOCAL int srcIpField;
LOCAL int dstPortField;
LOCAL int dstIpField;


/******************************************************************************/
LOCAL void arkime_rules_free_array(gpointer data)
{
    g_ptr_array_free(data, TRUE);
}
/******************************************************************************/
LOCAL void arkime_rules_parser_free_node(YamlNode_t *node)
{
    if (node->key)
        g_free(node->key);
    if (node->value != YAML_NODE_SEQUENCE_VALUE)
        g_free(node->value);
    if (node->values)
        g_ptr_array_free(node->values, TRUE);
    ARKIME_TYPE_FREE(YamlNode_t, node);
}
/******************************************************************************/
// expand turns a value of ${name} into that config value, Sigma values are literal
LOCAL YamlNode_t *arkime_rules_parser_add_node(YamlNode_t *parent, char *key, char *value, gboolean expand)
{
    YamlNode_t *node = ARKIME_TYPE_ALLOC(YamlNode_t);
    node->key = key;

    if (!value || value == YAML_NODE_SEQUENCE_VALUE)
        node->value = value;
    else if (expand && value[0] == '$' && value[1] == '{' && value[strlen(value) - 1] == '}') {
        value[strlen(value) - 1] = 0;
        char *config_value = arkime_config_str(NULL, value + 2, NULL);
        if (!config_value)
            CONFIGEXIT("Couldn't find config value %s", value + 2);
        g_free(value);
        node->value = config_value;
    } else {
        node->value = value;
    }

    if (value) {
        node->values = NULL;
    } else {
        node->values = g_ptr_array_new_with_free_func((GDestroyNotify)arkime_rules_parser_free_node);
    }

    if (parent) {
        if (!key) {
            char str[10];
            snprintf(str, sizeof(str), "%u", parent->values->len);
            node->key = g_strdup(str);
        }
        g_ptr_array_add(parent->values, node);
    }

    return node;
}
/******************************************************************************/
LOCAL GHashTable *loadDetectFiles; // detection id to the rules file that defined it, during one load
LOCAL GHashTable *loadDetectDefs;  // detection id to the distinct definitions of its rules not tuned off, during one load
LOCAL gboolean yamlSoft; // a parse error logs instead of exiting, for files reread while running

LOCAL YamlNode_t *arkime_rules_parser_parse_yaml(char *filename, YamlNode_t *parent, yaml_parser_t *parser, gboolean sequence, gboolean expand)
{

    char *key = NULL;
    YamlNode_t *node;

    int done = 0;
    while (!done) {
        yaml_event_t event;

        if (!yaml_parser_parse(parser, &event)) {
            if (!yamlSoft)
                CONFIGEXIT("%s:%zu - Parse error '%s'", filename, parser->problem_mark.line, parser->problem);
            LOG("ERROR - %s:%zu - Parse error '%s'", filename, parser->problem_mark.line, parser->problem);
            g_free(key);
            return NULL;
        }

#ifdef RULES_DEBUG
        LOG("%s %d", yaml_names[event.type], event.type);
#endif

        switch (event.type) {
        case YAML_NO_EVENT:
            done = 1;
            break;
        case YAML_SCALAR_EVENT:
#ifdef RULES_DEBUG
            LOG("SCALAR_EVENT: %s => %s", key, event.data.scalar.value);
#endif

            if (sequence) {
                arkime_rules_parser_add_node(parent, g_strdup((gchar *)event.data.scalar.value), YAML_NODE_SEQUENCE_VALUE, expand);
            } else if (key) {
                arkime_rules_parser_add_node(parent, key, g_strdup((gchar *)event.data.scalar.value), expand);
                key = NULL;
            } else {
                key = g_strdup((gchar *)event.data.scalar.value);
            }
            break;
        case YAML_SEQUENCE_START_EVENT:
        case YAML_MAPPING_START_EVENT: {
            gboolean root = FALSE;
            if (parent == NULL) {
                // One document, the next call reads the next one
                parent = node = arkime_rules_parser_add_node(NULL, g_strdup("root"), NULL, expand);
                root = TRUE;
                done = 1;
            } else {
                node = arkime_rules_parser_add_node(parent, key, NULL, expand);
            }
            key = NULL;
            if (arkime_rules_parser_parse_yaml(filename, node, parser, event.type == YAML_SEQUENCE_START_EVENT, expand) == NULL) {
                yaml_event_delete(&event);
                if (root)
                    arkime_rules_parser_free_node(parent);
                return NULL;
            }
            break;
        }
        case YAML_MAPPING_END_EVENT:
        case YAML_SEQUENCE_END_EVENT:
            done = 1;
        default:
            ;
        }
        yaml_event_delete(&event);
    }

    // A scalar with no value after it, such as an empty document
    g_free(key);
    return parent;
}
/******************************************************************************/
LOCAL void arkime_rules_parser_print(YamlNode_t *node, int level)
{
    static const char indent[] = "                                                             ";
    if (node->value == YAML_NODE_SEQUENCE_VALUE) {
        printf("%.*s - %s\n", level, indent, node->key);
    } else if (node->value) {
        printf("%.*s %s: %s\n", level, indent, node->key, node->value);
    } else {
        printf("%.*s %s:\n", level, indent, node->key);
        for (int i = 0; i < (int)node->values->len; i++)
            arkime_rules_parser_print(g_ptr_array_index(node->values, i), level + 1);
    }
}
/******************************************************************************/
LOCAL YamlNode_t *arkime_rules_parser_get(YamlNode_t *node, const char *path)
{

    while (1) {
        const char *colon = strchr(path, ':');
        int   len;

        if (colon)
            len = colon - path;
        else
            len = strlen(path);

        if (!node->values)
            return NULL;

        int i;
        for (i = 0; i < (int)node->values->len; i++) {
            const char *key = ((YamlNode_t *)g_ptr_array_index(node->values, i))->key;
            if (strncmp(path, key, len) == 0 && key[len] == 0)
                break;
        }
        if (i == (int)node->values->len)
            return NULL;
        node = g_ptr_array_index(node->values, i);

        if (!colon)
            return node;
        path += len + 1;
    }
}
/******************************************************************************/
LOCAL char *arkime_rules_parser_get_value(YamlNode_t *parent, const char *path)
{
    const YamlNode_t *node = arkime_rules_parser_get(parent, path);
    // A scalar in a sequence has no value, just the YAML_NODE_SEQUENCE_VALUE marker
    if (!node || node->value == YAML_NODE_SEQUENCE_VALUE)
        return NULL;
    return node->value;
}
/******************************************************************************/
LOCAL GPtrArray *arkime_rules_parser_get_values(YamlNode_t *parent, const char *path)
{
    const YamlNode_t *node = arkime_rules_parser_get(parent, path);
    if (!node)
        return NULL;
    return node->values;
}
/******************************************************************************/
/* fieldSet indexes, from a value to the rules to check when it is set */
LOCAL void arkime_rules_index_add(GHashTable **index, gboolean strKey, gpointer key, ArkimeRule_t *rule)
{
    if (!*index) {
        if (strKey)
            *index = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, arkime_rules_free_array);
        else
            *index = g_hash_table_new_full(NULL, NULL, NULL, arkime_rules_free_array);
    }

    GPtrArray *rules = g_hash_table_lookup(*index, key);
    if (!rules) {
        rules = g_ptr_array_new();
        g_hash_table_insert(*index, strKey ? g_strdup(key) : key, rules);
    }
    g_ptr_array_add(rules, rule);
}
/******************************************************************************/
#define ARKIME_RULES_LOWER(c) ((c) >= 'A' && (c) <= 'Z' ? (c) | 0x20 : (c))
#define ARKIME_RULES_GRAM_BIT(g) (((g) * 2654435761u) >> 16)

LOCAL uint32_t arkime_rules_gram(const uint8_t *str)
{
    return (uint32_t)ARKIME_RULES_LOWER(str[0]) << 24 | (uint32_t)ARKIME_RULES_LOWER(str[1]) << 16 |
           (uint32_t)ARKIME_RULES_LOWER(str[2]) << 8 | ARKIME_RULES_LOWER(str[3]);
}
/******************************************************************************/
LOCAL void arkime_rules_lits_free(ArkimeRulesLits_t *lits)
{
    g_hash_table_destroy(lits->grams);
    g_ptr_array_free(lits->shorts, TRUE);
    g_free(lits->lits);
    g_free(lits);
}
/******************************************************************************/
/* Index the head, tail and contains strings of a field by a 4 byte gram each,
 * picking the gram that the fewest strings share so far */
LOCAL ArkimeRulesLits_t *arkime_rules_lits_build(GHashTable *match)
{
    ArkimeRulesLits_t *lits = ARKIME_TYPE_ALLOC0(ArkimeRulesLits_t);
    lits->grams = g_hash_table_new_full(NULL, NULL, NULL, (GDestroyNotify)g_ptr_array_unref);
    lits->shorts = g_ptr_array_new();
    lits->lits = g_new0(ArkimeRulesLit_t, g_hash_table_size(match));

    GHashTableIter iter;
    const uint8_t *key;
    GPtrArray     *rules;
    int            n = 0;
    g_hash_table_iter_init(&iter, match);
    while (g_hash_table_iter_next(&iter, (gpointer *)&key, (gpointer *)&rules)) {
        ArkimeRulesLit_t *lit = &lits->lits[n++];
        lit->key = key;
        lit->rules = rules;
        const int len = key[1];
        if (len < 4) {
            g_ptr_array_add(lits->shorts, lit);
            continue;
        }

        uint32_t bestGram = 0;
        guint    bestNum = G_MAXUINT;
        for (int o = 0; o + 4 <= len; o++) {
            const uint32_t gram = arkime_rules_gram(key + 2 + o);
            const GPtrArray *same = g_hash_table_lookup(lits->grams, GUINT_TO_POINTER(gram));
            const guint num = same ? same->len : 0;
            if (num < bestNum) {
                bestNum = num;
                bestGram = gram;
                lit->off = o;
            }
        }
        GPtrArray *same = g_hash_table_lookup(lits->grams, GUINT_TO_POINTER(bestGram));
        if (!same) {
            same = g_ptr_array_new();
            g_hash_table_insert(lits->grams, GUINT_TO_POINTER(bestGram), same);
        }
        g_ptr_array_add(same, lit);
        const uint32_t bit = ARKIME_RULES_GRAM_BIT(bestGram);
        lits->filter[bit >> 6] |= 1ULL << (bit & 63);
    }
    return lits;
}
/******************************************************************************/
LOCAL void arkime_rules_index_ip(int pos, gboolean v4, const char *key, ArkimeRule_t *rule)
{
    if (!loading.fieldsTree4[pos]) {
        loading.fieldsTree4[pos] = New_Patricia(32);
        loading.fieldsTree6[pos] = New_Patricia(128);
    }

    patricia_node_t *node = make_and_lookup(v4 ? loading.fieldsTree4[pos] : loading.fieldsTree6[pos], (char *)key);
    if (!node)
        return;
    if (!node->data)
        node->data = g_ptr_array_new();
    g_ptr_array_add(node->data, rule);
}
/******************************************************************************/
LOCAL uint8_t *arkime_rules_str_match_key(int type, const char *key)
{
    int len = strlen(key);
    if (len > 255)
        CONFIGEXIT("Match %s is too large", key);

    uint8_t *nkey = g_malloc(len + 3);
    nkey[0] = type;
    nkey[1] = len;
    memcpy(nkey + 2, key, len + 1);
    return nkey;
}
/******************************************************************************/
/* Add a value of a fields: rule. The rule is compiled to an expression, and
 * for fieldSet rules the value is indexed so setting it checks the rule. */
LOCAL void arkime_rules_load_add_field(ArkimeRule_t *rule, ArkimeRulesV2Fields_t *fields, int pos, int mtype, const char *key)
{
    config.fields[pos]->ruleEnabled = 1;
    arkime_rulesv2_fields_add(fields, pos, FALSE, mtype, key);

    if (mtype != 0) {
        if (rule->setRule) {
            uint8_t *nkey = arkime_rules_str_match_key(mtype, key);
            arkime_rules_index_add(&loading.fieldsMatch[pos], TRUE, nkey, rule);
            g_free(nkey);
        }
        return;
    }

    switch (config.fields[pos]->type) {
    case ARKIME_FIELD_TYPE_INT:
    case ARKIME_FIELD_TYPE_INT_ARRAY:
    case ARKIME_FIELD_TYPE_INT_ARRAY_UNIQUE:
    case ARKIME_FIELD_TYPE_INT_HASH:
    case ARKIME_FIELD_TYPE_INT_GHASH: {
        const char *dash = key[0] != '-' ? strchr(key, '-') : NULL;
        uint32_t min, max;
        if (dash) {
            min = arkime_atoin(key, dash - key);
            max = atoi(dash + 1);
            if (min > max)
                CONFIGEXIT("Min %u > Max %u not allowed", min, max);
        } else {
            min = max = atoi(key);
        }

        if (!rule->setRule)
            break;

        // Small ranges are indexed as values
        if (max - min < 20) {
            for (uint32_t n = min; n <= max && n >= min; n++)
                arkime_rules_index_add(&loading.fieldsHash[pos], FALSE, (void *)(long)n, rule);
        } else {
            ArkimeRuleIntMatch_t match;
            match.min = min;
            match.max = max;
            arkime_rules_index_add(&loading.fieldsMatch[pos], FALSE, (gpointer)match.num, rule);
        }
        break;
    }

    case ARKIME_FIELD_TYPE_FLOAT:
    case ARKIME_FIELD_TYPE_FLOAT_ARRAY:
    case ARKIME_FIELD_TYPE_FLOAT_GHASH:
        if (key[0] != '-' && strchr(key, '-') != 0)
            LOGEXIT("Range match not supported for float fields");

        if (rule->setRule) {
            float f = atof(key);
            uint32_t fint;
            memcpy(&fint, &f, 4);
            arkime_rules_index_add(&loading.fieldsHash[pos], FALSE, (gpointer)(long)fint, rule);
        }
        break;

    case ARKIME_FIELD_TYPE_IP:
    case ARKIME_FIELD_TYPE_IP_GHASH:
        if (strchr(key, '-') != 0)
            LOGEXIT("Range match not supported for ip fields");

        if (!rule->setRule)
            break;
        if (strcmp(key, "ipv4") == 0)
            arkime_rules_index_ip(pos, TRUE, "0.0.0.0/0", rule);
        else if (strcmp(key, "ipv6") == 0)
            arkime_rules_index_ip(pos, FALSE, "::/0", rule);
        else
            arkime_rules_index_ip(pos, strchr(key, '.') != 0, key, rule);
        break;

    case ARKIME_FIELD_TYPE_STR:
    case ARKIME_FIELD_TYPE_STR_ARRAY:
    case ARKIME_FIELD_TYPE_STR_HASH:
    case ARKIME_FIELD_TYPE_STR_GHASH:
        if (rule->setRule)
            arkime_rules_index_add(&loading.fieldsHash[pos], TRUE, (gpointer)key, rule);
        break;

    case ARKIME_FIELD_TYPE_OBJECT:
        // Unsupported
        break;
    }
}
/******************************************************************************/
// kinds is field pos to 1 for normal or 2 for ! fields, they can't be mixed
LOCAL void arkime_rules_parser_load_add_field_not(const char *filename, ArkimeRule_t *rule, ArkimeRulesV2Fields_t *fields, GHashTable *kinds, YamlNode_t *node)
{
    if (rule->setRule) {
        CONFIGEXIT("%s:'%s' NOT rules are not supported for fieldSet rules", filename, rule->name);
    }

    int pos = arkime_field_by_exp(node->key + 1);
    if (pos == -1)
        CONFIGEXIT("%s:'%s' Couldn't find field '%s'", filename, rule->name, node->key + 1);

    if (GPOINTER_TO_INT(g_hash_table_lookup(kinds, GINT_TO_POINTER(pos))) == 1)
        CONFIGEXIT("%s:'%s' Can't have both ! and normal fields: %s", filename, rule->name, node->key + 1);
    g_hash_table_insert(kinds, GINT_TO_POINTER(pos), GINT_TO_POINTER(2));

    switch (config.fields[pos]->type) {
    case ARKIME_FIELD_TYPE_STR:
    case ARKIME_FIELD_TYPE_STR_ARRAY:
    case ARKIME_FIELD_TYPE_STR_HASH:
    case ARKIME_FIELD_TYPE_STR_GHASH:
    case ARKIME_FIELD_TYPE_INT:
    case ARKIME_FIELD_TYPE_INT_ARRAY:
    case ARKIME_FIELD_TYPE_INT_HASH:
    case ARKIME_FIELD_TYPE_INT_GHASH:
        break;
    default:
        CONFIGEXIT("%s:'%s' Currently only string and integer fields support NOT rules %s", filename, rule->name, node->key + 1);
    }

    if (node->value) {
        arkime_rulesv2_fields_add(fields, pos, TRUE, ARKIME_RULESV2_FIELDS_EXACT, node->value);
    } else {
        for (int j = 0; j < (int)node->values->len; j++) {
            const YamlNode_t *fnode = g_ptr_array_index(node->values, j);
            arkime_rulesv2_fields_add(fields, pos, TRUE, ARKIME_RULESV2_FIELDS_EXACT, fnode->key);
        }
    }
}
/******************************************************************************/
/* Index a fieldSet expression rule under the values that can make it true,
 * in the same indexes as fields: rules plus fieldsAny for any new value. */
LOCAL void arkime_rules_load_triggers(ArkimeRule_t *rule)
{
    const ArkimeRulesV2Trigger_t *triggers;
    const int num = arkime_rulesv2_triggers(rule->prog, &triggers);

    for (int t = 0; t < num; t++) {
        const ArkimeRulesV2Trigger_t *trigger = &triggers[t];
        const int pos = trigger->field;
        config.fields[pos]->ruleEnabled = 1;

        switch (trigger->kind) {
        case ARKIME_RULESV2_TRIGGER_ANY:
            if (!loading.fieldsAny[pos])
                loading.fieldsAny[pos] = g_ptr_array_new();
            g_ptr_array_add(loading.fieldsAny[pos], rule);
            break;
        case ARKIME_RULESV2_TRIGGER_INT:
            arkime_rules_index_add(&loading.fieldsHash[pos], FALSE, (gpointer)(long)trigger->imin, rule);
            break;
        case ARKIME_RULESV2_TRIGGER_INT_RANGE: {
            ArkimeRuleIntMatch_t match;
            match.min = trigger->imin;
            match.max = trigger->imax;
            arkime_rules_index_add(&loading.fieldsMatch[pos], FALSE, (gpointer)match.num, rule);
            break;
        }
        case ARKIME_RULESV2_TRIGGER_FLOAT: {
            uint32_t fint;
            memcpy(&fint, &trigger->f, 4);
            arkime_rules_index_add(&loading.fieldsHash[pos], FALSE, (gpointer)(long)fint, rule);
            break;
        }
        case ARKIME_RULESV2_TRIGGER_STR:
            arkime_rules_index_add(&loading.fieldsHash[pos], TRUE, trigger->str, rule);
            break;
        case ARKIME_RULESV2_TRIGGER_HEAD:
        case ARKIME_RULESV2_TRIGGER_TAIL:
        case ARKIME_RULESV2_TRIGGER_CONTAINS: {
            const int type = (trigger->kind == ARKIME_RULESV2_TRIGGER_HEAD ? ARKIME_RULES_STR_MATCH_HEAD :
                              trigger->kind == ARKIME_RULESV2_TRIGGER_TAIL ? ARKIME_RULES_STR_MATCH_TAIL : ARKIME_RULES_STR_MATCH_CONTAINS) |
                             (trigger->nocase ? ARKIME_RULES_STR_MATCH_NOCASE : 0);
            uint8_t *nkey = arkime_rules_str_match_key(type, trigger->str);
            arkime_rules_index_add(&loading.fieldsMatch[pos], TRUE, nkey, rule);
            g_free(nkey);
            break;
        }
        case ARKIME_RULESV2_TRIGGER_CIDR:
            arkime_rules_index_ip(pos, trigger->family == 4, trigger->str, rule);
            break;
        }
    }
}
/******************************************************************************/
#define ARKIME_RULES_DEFINITION_MAX 4096
// Every record carries the definition, so a long one is cut on a UTF-8 boundary
LOCAL char *arkime_rules_definition_cap(char *def)
{
    if (strlen(def) <= ARKIME_RULES_DEFINITION_MAX)
        return def;
    int len = ARKIME_RULES_DEFINITION_MAX;
    while (len > 0 && ((unsigned char)def[len] & 0xc0) == 0x80)
        len--;
    char *cut = g_strdup_printf("%.*s...", len, def);
    g_free(def);
    return cut;
}
/******************************************************************************/
// What the rule matches on, saved with its detection records for the viewer to show
LOCAL char *arkime_rules_definition(const char *bpf, const GPtrArray *fields, const char *expression)
{
    if (expression)
        return arkime_rules_definition_cap(g_strstrip(g_strdup(expression)));
    if (bpf)
        return arkime_rules_definition_cap(g_strdup_printf("bpf: %s", bpf));

    GString *def = g_string_new(NULL);
    for (int i = 0; fields && i < (int)fields->len; i++) {
        const YamlNode_t *node = g_ptr_array_index(fields, i);
        g_string_append_printf(def, "%s%s: ", def->len ? "\n" : "", node->key);
        if (node->value) {
            g_string_append(def, node->value);
        } else {
            for (int j = 0; node->values && j < (int)node->values->len; j++) {
                const YamlNode_t *fnode = g_ptr_array_index(node->values, j);
                g_string_append_printf(def, "%s%s", j ? ", " : "", fnode->key);
            }
        }
    }
    return arkime_rules_definition_cap(g_string_free(def, FALSE));
}
/******************************************************************************/
// Every rule raising a detection gives it the same definitions, so a reload with no change rebuilds nothing
LOCAL char *arkime_rules_detect_definition(const char *ruleId)
{
    const GPtrArray *defs = g_hash_table_lookup(loadDetectDefs, ruleId);
    if (!defs)
        return NULL;
    GString *joined = g_string_new(NULL);
    for (guint i = 0; i < defs->len; i++)
        g_string_append_printf(joined, "%s%s", i ? "\n---\n" : "", (char *)g_ptr_array_index(defs, i));
    return arkime_rules_definition_cap(g_string_free(joined, FALSE));
}
/******************************************************************************/
// collect only gathers each detection's definitions, a second pass loads the rules
LOCAL void arkime_rules_parser_load_rule(char *filename, YamlNode_t *parent, gboolean collect)
{
    const char *name = arkime_rules_parser_get_value(parent, "name");
    if (!name)
        CONFIGEXIT("%s: name required for rule", filename);

    const char *when = arkime_rules_parser_get_value(parent, "when");
    if (!when)
        CONFIGEXIT("%s: when required for rule '%s'", filename, name);

    const char *bpf = arkime_rules_parser_get_value(parent, "bpf");
    GPtrArray *fields = arkime_rules_parser_get_values(parent, "fields");
    const char *expression = arkime_rules_parser_get_value(parent, "expression");

    if (!bpf && !fields && !expression)
        CONFIGEXIT("%s: bpf, fields, or expressions required for rule '%s'", filename, name);

    if ((bpf && fields) || (bpf && expression) || (fields && expression))
        CONFIGEXIT("%s: Only one of bpf, fields, or expressions can be set for rule '%s'", filename, name);

    for (int i = 0; fields && i < (int)fields->len; i++) {
        const YamlNode_t *node = g_ptr_array_index(fields, i);
        if (node->value == YAML_NODE_SEQUENCE_VALUE)
            CONFIGEXIT("%s: fields for rule '%s' must be field: values, %s isn't", filename, name, node->key);
    }

    GPtrArray  *ops = arkime_rules_parser_get_values(parent, "ops");
    GPtrArray  *detect = arkime_rules_parser_get_values(parent, "detect");
    if (!ops && !detect)
        CONFIGEXIT("%s: ops or detect required for rule '%s'", filename, name);
    for (int i = 0; ops && i < (int)ops->len; i++) {
        const YamlNode_t *node = g_ptr_array_index(ops, i);
        if (!node->value || node->value == YAML_NODE_SEQUENCE_VALUE)
            CONFIGEXIT("%s: ops for rule '%s' must be field: value, %s isn't", filename, name, node->key);
    }

    char *log = arkime_rules_parser_get_value(parent, "log");

    int type = 0;
    int saveFlags = 0;
    if (strcmp(when, "everyPacket") == 0) {
        type = ARKIME_RULE_TYPE_EVERY_PACKET;
        if (!bpf)
            CONFIGEXIT("%s: everyPacket only supports bpf", filename);
    } else if (strcmp(when, "sessionSetup") == 0) {
        type = ARKIME_RULE_TYPE_SESSION_SETUP;
    } else if (strcmp(when, "afterClassify") == 0) {
        type = ARKIME_RULE_TYPE_AFTER_CLASSIFY;
        if (bpf)
            CONFIGEXIT("%s: %s doesn't support bpf", filename, when);
    } else if (strcmp(when, "fieldSet") == 0) {
        type = ARKIME_RULE_TYPE_FIELD_SET;
        if (bpf)
            CONFIGEXIT("%s: %s doesn't support bpf", filename, when);
    } else if (strcmp(when, "beforeMiddleSave") == 0) {
        type = ARKIME_RULE_TYPE_BEFORE_SAVE;
        saveFlags = ARKIME_SAVE_FLAG_MIDDLE;
        if (bpf)
            CONFIGEXIT("%s: %s doesn't support bpf", filename, when);
    } else if (strcmp(when, "beforeFinalSave") == 0) {
        type = ARKIME_RULE_TYPE_BEFORE_SAVE;
        saveFlags = ARKIME_SAVE_FLAG_FINAL;
        if (bpf)
            CONFIGEXIT("%s: %s doesn't support bpf", filename, when);
    } else if (strcmp(when, "beforeBothSave") == 0) {
        type = ARKIME_RULE_TYPE_BEFORE_SAVE;
        saveFlags = ARKIME_SAVE_FLAG_BOTH;
        if (bpf)
            CONFIGEXIT("%s: %s doesn't support bpf", filename, when);
    } else {
        CONFIGEXIT("%s: Unknown when '%s'", filename, when);
    }

    if (collect && !detect)
        return;

    // Sigma rules carry their Sigma metadata for tuning to match on
    char *definition = detect ? arkime_rules_definition(bpf, fields, expression) : NULL;
    ArkimeDetectionSource_t src = {
        filename,
        arkime_rules_parser_get_value(parent, "sigma-level"),
        arkime_rules_parser_get_value(parent, "sigma-status"),
        arkime_rules_parser_get_value(parent, "sigma-tags"),
        definition
    };
    GString    *spec = NULL;
    char       *ruleId = NULL;
    const char *detectMessage = NULL;
    gboolean    detectOff = FALSE;
    if (detect) {
        // The detection's id is detect: id or the rule's name, its other keys are its spec
        spec = g_string_new(NULL);
        const char *id = NULL;
        gboolean    named = FALSE;
        for (int i = 0; i < (int)detect->len; i++) {
            const YamlNode_t *node = g_ptr_array_index(detect, i);
            if (!node->value || node->value == YAML_NODE_SEQUENCE_VALUE)
                CONFIGEXIT("%s: detect %s for rule '%s' must be a value", filename, node->key, name);
            if (strchr(node->value, ';'))
                CONFIGEXIT("%s: detect %s for rule '%s' can't have a ;", filename, node->key, name);
            if (strcmp(node->key, "id") == 0)
                id = node->value;
            else if (strcmp(node->key, "message") == 0)
                detectMessage = node->value;
            else {
                named |= strcmp(node->key, "name") == 0;
                g_string_append_printf(spec, "%s%s:%s", spec->len ? ";" : "", node->key, node->value);
            }
        }
        if (!named) {
            if (strchr(name, ';'))
                CONFIGEXIT("%s: rule '%s' names its detection, so it can't have a ;, give the detection a name with detect: name", filename, name);
            g_string_append_printf(spec, "%sname:%s", spec->len ? ";" : "", name);
        }
        ruleId = g_strdup(id ? id : name);
        if (!id) {
            for (char *c = ruleId; *c; c++) {
                if (!g_ascii_isalnum(*c) && *c != '.' && *c != '_' && *c != '-' && *c != ':')
                    *c = '-';
            }
        }

        // Several files can raise one detection, tuning by file: then only knows the last one's
        if (loadDetectFiles && !collect) {
            const char *other = g_hash_table_lookup(loadDetectFiles, ruleId);
            if (!other)
                g_hash_table_insert(loadDetectFiles, g_strdup(ruleId), g_strdup(filename));
            else if (*other && strcmp(other, filename) != 0) {
                LOG("WARNING - Detection %s is raised by rules in %s and %s, tuning that changes it uses %s", ruleId, other, filename, filename);
                g_hash_table_insert(loadDetectFiles, g_strdup(ruleId), g_strdup(""));
            }
        }

        // Disable and enable are per rule, by the rule's own file and Sigma metadata, so a
        // shared detection keeps the rules that weren't turned off. One whose only job is the
        // detection isn't compiled, the detection is still defined so tuning can turn it back on.
        detectOff = arkime_detection_tuned_off(ruleId, spec->str, &src);

        // Rules sharing a detection show every definition, one tuned off adds none
        if (collect) {
            if (!detectOff && definition) {
                GPtrArray *defs = g_hash_table_lookup(loadDetectDefs, ruleId);
                if (!defs) {
                    defs = g_ptr_array_new_with_free_func(g_free);
                    g_hash_table_insert(loadDetectDefs, g_strdup(ruleId), defs);
                }
                guint d = 0;
                while (d < defs->len && strcmp(g_ptr_array_index(defs, d), definition) != 0)
                    d++;
                if (d == defs->len)
                    g_ptr_array_add(defs, g_strdup(definition));
            }
            g_free(ruleId);
            g_string_free(spec, TRUE);
            g_free(definition);
            return;
        }
        char *def = loadDetectDefs ? arkime_rules_detect_definition(ruleId) : NULL;
        if (def) {
            g_free(definition);
            definition = def;
            src.definition = definition;
        }

        if (detectOff && !ops && !(log && strcasecmp(log, "true") == 0)) {
            arkime_detection_define_rules(ruleId, spec->str, &src);
            g_free(ruleId);
            g_string_free(spec, TRUE);
            g_free(definition);
            return;
        }
    }

    ArkimeRule_t *rule = ARKIME_TYPE_ALLOC0_ALIGNED(ArkimeRule_t);
    g_ptr_array_add(loading.rules[type], rule);
    rule->name = g_strdup(name);
    rule->filename = g_strdup(filename);
    rule->saveFlags = saveFlags;
    rule->log = log && strcasecmp(log, "true") == 0;
    rule->setRule = type == ARKIME_RULE_TYPE_FIELD_SET;
    if (bpf)
        rule->bpf = g_strdup(bpf);
    if (expression) {
        rule->prog = arkime_rulesv2_compile(filename, rule->name, type, expression);
        if (rule->setRule)
            arkime_rules_load_triggers(rule);
    }

    if (fields) {
        ArkimeRulesV2Fields_t *builder = arkime_rulesv2_fields_new();
        GHashTable *kinds = g_hash_table_new(NULL, NULL);

        for (int i = 0; i < (int)fields->len; i++) {
            YamlNode_t *node = g_ptr_array_index(fields, i);
            int mtype = 0;

            if (node->key[0] == '!') {
                arkime_rules_parser_load_add_field_not(filename, rule, builder, kinds, node);
                continue;
            }

            char *comma = strchr(node->key, ',');
            if (comma) {
                *comma = 0;
                comma++;
                if (strcmp(comma, "tail") == 0 || strcmp(comma, "endsWith") == 0) {
                    mtype = ARKIME_RULES_STR_MATCH_TAIL;
                } else if (strcmp(comma, "head") == 0 || strcmp(comma, "startsWith") == 0) {
                    mtype = ARKIME_RULES_STR_MATCH_HEAD;
                } else if (strcmp(comma, "contains") == 0) {
                    mtype = ARKIME_RULES_STR_MATCH_CONTAINS;
                } else {
                    CONFIGEXIT("Rule field %s doesn't support modifier %s", node->key, comma);
                }
            }

            int pos = arkime_field_by_exp(node->key);
            if (pos == -1)
                CONFIGEXIT("%s Couldn't find field '%s'", filename, node->key);

            if (GPOINTER_TO_INT(g_hash_table_lookup(kinds, GINT_TO_POINTER(pos))) == 2)
                CONFIGEXIT("%s: Can't have both ! and normal fields: %s", filename, node->key);
            g_hash_table_insert(kinds, GINT_TO_POINTER(pos), GINT_TO_POINTER(1));

            const ArkimeFieldType ftype = config.fields[pos]->type;
            if (ftype == ARKIME_FIELD_TYPE_OBJECT)
                CONFIGEXIT("%s: Currently don't support any generic object fields", filename);
            if (mtype != 0 && !ARKIME_FIELD_TYPE_IS_STR(ftype))
                CONFIGEXIT("Rule field %s doesn't support modifier %s", node->key, comma);

            if (node->value) {
                arkime_rules_load_add_field(rule, builder, pos, mtype, node->value);
            } else {
                for (int j = 0; j < (int)node->values->len; j++) {
                    const YamlNode_t *fnode = g_ptr_array_index(node->values, j);
                    arkime_rules_load_add_field(rule, builder, pos, mtype, fnode->key);
                }
            }
        }

        g_hash_table_destroy(kinds);
        rule->prog = arkime_rulesv2_fields_compile(builder, filename, rule->name, type);
    }

    if (detect) {
        const int detection = arkime_detection_define_rules(ruleId, spec->str, &src);
        rule->detection = detectOff ? 0 : detection + 1;
        rule->detectMessage = g_strdup(detectMessage);
        g_free(ruleId);
        g_string_free(spec, TRUE);
        g_free(definition);
    }

    arkime_field_ops_init(&rule->ops, ops ? ops->len : 0, ARKIME_FIELD_OPS_FLAGS_COPY);
    for (int i = 0; ops && i < (int)ops->len; i++) {
        YamlNode_t *node = g_ptr_array_index(ops, i);
        int pos = arkime_field_by_exp(node->key);
        if (pos == -1)
            CONFIGEXIT("%s Couldn't find field '%s'", filename, node->key);
        arkime_field_ops_add(&rule->ops, pos, node->value, strlen(node->value));
    }
}
/******************************************************************************/
typedef struct {
    char       *filename;
    YamlNode_t *node;
} ArkimeRulePending_t;

LOCAL void arkime_rules_pending_add(char *filename, YamlNode_t *node, const char *name, gboolean isDisabled, GPtrArray *pending)
{
    for (guint p = 0; p < pending->len;) {
        ArkimeRulePending_t *prev = g_ptr_array_index(pending, p);
        if (prev->filename == filename || strcmp(arkime_rules_parser_get_value(prev->node, "name"), name) != 0) {
            p++;
            continue;
        }
        LOG("%s: rule '%s' %s the one from %s", filename, name, isDisabled ? "disables" : "replaces", prev->filename);
        ARKIME_TYPE_FREE(ArkimeRulePending_t, prev);
        g_ptr_array_remove_index(pending, p);
    }

    if (isDisabled)
        return;

    ArkimeRulePending_t *rp = ARKIME_TYPE_ALLOC0(ArkimeRulePending_t);
    rp->filename = filename;
    rp->node = node;
    g_ptr_array_add(pending, rp);
}
/******************************************************************************/
/* Collect the rules of one file. A rule with the same name as ones collected from earlier
 * files replaces them, so files loaded later (user files after default.*) override earlier
 * ones. A rule with just name: and disabled: true removes them instead. Rules in the same
 * file don't replace each other, names never had to be unique.
 */
LOCAL void arkime_rules_parser_load_file(char *filename, YamlNode_t *parent, GPtrArray *pending)
{
    const char *str;
    GPtrArray  *rules;

    str = arkime_rules_parser_get_value(parent, "version");
    if (!str || strcmp(str, "1") != 0) {
        CONFIGEXIT("%s: Missing version: 1", filename);
    }

    if (!arkime_rules_parser_get(parent, "rules")) {
        CONFIGEXIT("%s: Missing rules", filename);
    }

    // rules: [] or an empty rules: is a valid file with nothing in it
    rules = arkime_rules_parser_get_values(parent, "rules");
    for (int i = 0; rules && i < (int)rules->len; i++) {
        YamlNode_t *node = g_ptr_array_index(rules, i);
        const char *name = arkime_rules_parser_get_value(node, "name");
        if (!name)
            CONFIGEXIT("%s: name required for rule", filename);

        const char *disabled = arkime_rules_parser_get_value(node, "disabled");
        arkime_rules_pending_add(filename, node, name, disabled && strcasecmp(disabled, "true") == 0, pending);
    }
}
/******************************************************************************/
LOCAL void arkime_rules_guard_add(GArray **array, uint32_t r)
{
    if (!*array)
        *array = g_array_new(FALSE, FALSE, sizeof(uint32_t));
    // A rule with several guards on one value is only added once
    if ((*array)->len == 0 || g_array_index(*array, uint32_t, (*array)->len - 1) != r)
        g_array_append_val(*array, r);
}
/******************************************************************************/
LOCAL void arkime_rules_guards_free_array(gpointer data)
{
    g_array_free(data, TRUE);
}
/******************************************************************************/
LOCAL ArkimeRulesGuards_t *arkime_rules_guards_build(const GPtrArray *rules)
{
    ArkimeRulesGuards_t *g = ARKIME_TYPE_ALLOC0(ArkimeRulesGuards_t);
    g->always = g_array_new(FALSE, FALSE, sizeof(uint32_t));

    for (uint32_t r = 0; r < rules->len; r++) {
        const ArkimeRule_t *rule = g_ptr_array_index(rules, r);
        const ArkimeRulesV2Trigger_t *guards;
        const int num = rule->prog ? arkime_rulesv2_guards(rule->prog, &guards) : -1;
        if (num < 0) {
            g_array_append_val(g->always, r);
            continue;
        }
        // num == 0 is a rule that is never true, it isn't run
        g->guarded++;
        for (int i = 0; i < num; i++) {
            const ArkimeRulesV2Trigger_t *guard = &guards[i];
            const int side = guard->field == dstIpField || guard->field == dstPortField;
            switch (guard->kind) {
            case ARKIME_RULESV2_TRIGGER_CIDR: {
                patricia_tree_t **tree = guard->family == 4 ? &g->tree4[side] : &g->tree6[side];
                if (!*tree)
                    *tree = New_Patricia(guard->family == 4 ? 32 : 128);
                patricia_node_t *node = make_and_lookup(*tree, guard->str);
                arkime_rules_guard_add((GArray **)&node->data, r);
                break;
            }
            case ARKIME_RULESV2_TRIGGER_INT: {
                if (!g->ports[side])
                    g->ports[side] = g_hash_table_new_full(NULL, NULL, NULL, arkime_rules_guards_free_array);
                GArray *array = g_hash_table_lookup(g->ports[side], GUINT_TO_POINTER((uint32_t)guard->imin));
                const gboolean isNew = !array;
                arkime_rules_guard_add(&array, r);
                if (isNew)
                    g_hash_table_insert(g->ports[side], GUINT_TO_POINTER((uint32_t)guard->imin), array);
                break;
            }
            case ARKIME_RULESV2_TRIGGER_INT_RANGE: {
                if (!g->ranges[side])
                    g->ranges[side] = g_array_new(FALSE, FALSE, sizeof(ArkimeRulesGuardRange_t));
                ArkimeRulesGuardRange_t range = {(uint32_t)guard->imin, (uint32_t)guard->imax, NULL};
                arkime_rules_guard_add(&range.rules, r);
                g_array_append_val(g->ranges[side], range);
                break;
            }
            default:
                break;
            }
        }
    }
    return g;
}
/******************************************************************************/
LOCAL void arkime_rules_guards_free(ArkimeRulesGuards_t *g)
{
    if (!g)
        return;
    for (int side = 0; side < 2; side++) {
        if (g->tree4[side])
            Destroy_Patricia(g->tree4[side], arkime_rules_guards_free_array);
        if (g->tree6[side])
            Destroy_Patricia(g->tree6[side], arkime_rules_guards_free_array);
        if (g->ports[side])
            g_hash_table_destroy(g->ports[side]);
        if (g->ranges[side]) {
            for (guint i = 0; i < g->ranges[side]->len; i++)
                g_array_free(g_array_index(g->ranges[side], ArkimeRulesGuardRange_t, i).rules, TRUE);
            g_array_free(g->ranges[side], TRUE);
        }
    }
    g_array_free(g->always, TRUE);
    ARKIME_TYPE_FREE(ArkimeRulesGuards_t, g);
}
/******************************************************************************/
LOCAL int arkime_rules_uint32_cmp(gconstpointer a, gconstpointer b)
{
    const uint32_t x = *(const uint32_t *)a, y = *(const uint32_t *)b;
    return x < y ? -1 : x > y;
}
/******************************************************************************/
LOCAL void arkime_rules_candidates_ip(GArray *cands, patricia_tree_t *tree4, patricia_tree_t *tree6, const struct in6_addr *ip)
{
    patricia_node_t *nodes[PATRICIA_MAXBITS + 1];
    int cnt = 0;
    if (IN6_IS_ADDR_V4MAPPED(ip)) {
        if (tree4)
            cnt = patricia_search_all2(tree4, ((u_char *)ip->s6_addr) + 12, 32, nodes, PATRICIA_MAXBITS + 1);
    } else if (tree6) {
        cnt = patricia_search_all2(tree6, (u_char *)ip->s6_addr, 128, nodes, PATRICIA_MAXBITS + 1);
    }
    for (int i = 0; i < cnt; i++) {
        const GArray *rules = nodes[i]->data;
        g_array_append_vals(cands, rules->data, rules->len);
    }
}
/******************************************************************************/
LOCAL void arkime_rules_candidates_port(GArray *cands, const ArkimeRulesGuards_t *g, int side, uint32_t port)
{
    if (g->ports[side]) {
        const GArray *rules = g_hash_table_lookup(g->ports[side], GUINT_TO_POINTER(port));
        if (rules)
            g_array_append_vals(cands, rules->data, rules->len);
    }
    if (g->ranges[side]) {
        for (guint i = 0; i < g->ranges[side]->len; i++) {
            const ArkimeRulesGuardRange_t *range = &g_array_index(g->ranges[side], ArkimeRulesGuardRange_t, i);
            if (port >= range->min && port <= range->max)
                g_array_append_vals(cands, range->rules->data, range->rules->len);
        }
    }
}
/******************************************************************************/
LOCAL GArray *candBufs[ARKIME_RULE_TYPE_NUM][ARKIME_MAX_PACKET_THREADS];

/* The rule numbers of a stage that could match the session, in file order. NULL when
 * no rule of the stage has guards, then every rule runs. */
LOCAL const GArray *arkime_rules_candidates(const ArkimeRulesGuards_t *g, const ArkimeSession_t *session, GArray **buf)
{
    if (!g || g->guarded == 0)
        return NULL;
    if (!*buf)
        *buf = g_array_sized_new(FALSE, FALSE, sizeof(uint32_t), 64);
    GArray *cands = *buf;
    g_array_set_size(cands, 0);

    g_array_append_vals(cands, g->always->data, g->always->len);
    const guint always = cands->len;
    arkime_rules_candidates_ip(cands, g->tree4[0], g->tree6[0], &session->addr1);
    arkime_rules_candidates_ip(cands, g->tree4[1], g->tree6[1], &session->addr2);
    arkime_rules_candidates_port(cands, g, 0, session->port1);
    arkime_rules_candidates_port(cands, g, 1, session->port2);

    if (cands->len > always) {
        g_array_sort(cands, arkime_rules_uint32_cmp);
        guint o = 1;
        for (guint i = 1; i < cands->len; i++) {
            if (g_array_index(cands, uint32_t, i) != g_array_index(cands, uint32_t, o - 1))
                g_array_index(cands, uint32_t, o++) = g_array_index(cands, uint32_t, i);
        }
        g_array_set_size(cands, o);
    }
    return cands;
}
/******************************************************************************/
LOCAL void arkime_rules_load_complete()
{
    char      **bpfs;
    GRegex     *regex = g_regex_new(":\\s*(\\d+)\\s*$", 0, 0, 0);

    for (int t = 0; t < ARKIME_RULE_TYPE_NUM; t++) {
        if (!loading.rules[t])
            loading.rules[t] = g_ptr_array_new();
    }

    bpfs = arkime_config_str_list(NULL, "dontSaveBPFs", NULL);
    int pos = arkime_field_by_exp("_maxPacketsToSave");
    gint start_pos;
    if (bpfs) {
        for (int i = 0; bpfs[i]; i++) {
            ArkimeRule_t *rule = ARKIME_TYPE_ALLOC0_ALIGNED(ArkimeRule_t);
            g_ptr_array_add(loading.rules[ARKIME_RULE_TYPE_SESSION_SETUP], rule);
            rule->filename = g_strdup("dontSaveBPFs");
            arkime_field_ops_init(&rule->ops, 1, ARKIME_FIELD_OPS_FLAGS_COPY);

            GMatchInfo *match_info = 0;
            g_regex_match(regex, bpfs[i], 0, &match_info);
            if (g_match_info_matches(match_info)) {
                g_match_info_fetch_pos(match_info, 0, &start_pos, NULL);
                rule->bpf = g_strndup(bpfs[i], start_pos);
                char *fetched = g_match_info_fetch(match_info, 1);
                arkime_field_ops_add(&rule->ops, pos, fetched, -1);
                g_free(fetched);
            } else {
                rule->bpf = g_strdup(bpfs[i]);
                arkime_field_ops_add(&rule->ops, pos, "1", -1);
            }
            g_match_info_free(match_info);
        }
        g_strfreev(bpfs);
    }

    bpfs = arkime_config_str_list(NULL, "minPacketsSaveBPFs", NULL);
    pos = arkime_field_by_exp("_minPacketsBeforeSavingSPI");
    if (bpfs) {
        for (int i = 0; bpfs[i]; i++) {
            ArkimeRule_t *rule = ARKIME_TYPE_ALLOC0_ALIGNED(ArkimeRule_t);
            g_ptr_array_add(loading.rules[ARKIME_RULE_TYPE_SESSION_SETUP], rule);
            rule->filename = g_strdup("minPacketsSaveBPFs");
            arkime_field_ops_init(&rule->ops, 1, ARKIME_FIELD_OPS_FLAGS_COPY);

            GMatchInfo *match_info = 0;
            g_regex_match(regex, bpfs[i], 0, &match_info);
            if (g_match_info_matches(match_info)) {
                g_match_info_fetch_pos(match_info, 0, &start_pos, NULL);
                rule->bpf = g_strndup(bpfs[i], start_pos);
                char *fetched = g_match_info_fetch(match_info, 1);
                arkime_field_ops_add(&rule->ops, pos, fetched, -1);
                g_free(fetched);
            } else {
                rule->bpf = g_strdup(bpfs[i]);
                arkime_field_ops_add(&rule->ops, pos, "1", -1);
            }
            g_match_info_free(match_info);
        }
        g_strfreev(bpfs);
    }
    g_regex_unref(regex);

    const int guardTypes[] = {ARKIME_RULE_TYPE_SESSION_SETUP, ARKIME_RULE_TYPE_AFTER_CLASSIFY, ARKIME_RULE_TYPE_BEFORE_SAVE};
    for (int i = 0; i < 3; i++)
        loading.guards[guardTypes[i]] = arkime_rules_guards_build(loading.rules[guardTypes[i]]);

    ArkimeRulesDeferState_t deferState;
    deferState.removed = g_hash_table_new_full(NULL, NULL, NULL, (GDestroyNotify)g_array_unref);
    deferState.relied = g_hash_table_new_full(NULL, NULL, NULL, (GDestroyNotify)g_array_unref);
    for (int pos = 0; pos < ARKIME_FIELDS_MAX; pos++) {
        if (loading.fieldsMatch[pos] && !ARKIME_FIELD_TYPE_IS_INT(config.fields[pos]->type))
            loading.fieldsLits[pos] = arkime_rules_lits_build(loading.fieldsMatch[pos]);
        if (loading.fieldsHash[pos] && ARKIME_FIELD_TYPE_IS_STR(config.fields[pos]->type))
            arkime_rules_defer_build(pos, &deferState);
    }
    g_hash_table_destroy(deferState.removed);
    g_hash_table_destroy(deferState.relied);

    ArkimeRulesInfo_t *next = ARKIME_TYPE_ALLOC(ArkimeRulesInfo_t);
    memcpy(next, &loading, sizeof(loading));
    memset(&loading, 0, sizeof(loading));
    ARKIME_THREAD_ATOMIC_STORE(current, next);

    // Precompile each rule's bpf for every supported DLT now that current is set.
    arkime_rules_recompile();
}
/******************************************************************************/
void arkime_rules_bpfp_free(gpointer data)
{
    struct bpf_program *bpfp = data;
    if (bpfp->bf_len)
        pcap_freecode(bpfp);
    g_free(bpfp);
}
/******************************************************************************/
LOCAL void arkime_rules_defer_free(ArkimeRulesDefer_t *defer)
{
    g_hash_table_destroy(defer->rules);
    for (int side = 0; side < 2; side++) {
        if (defer->tree4[side]) {
            Destroy_Patricia(defer->tree4[side], arkime_rules_free_array);
            Destroy_Patricia(defer->tree6[side], arkime_rules_free_array);
        }
        if (defer->ports[side])
            g_hash_table_destroy(defer->ports[side]);
    }
    g_free(defer);
}
/******************************************************************************/
/******************************************************************************/
LOCAL gboolean arkime_rules_defer_has(GHashTable *hash, const ArkimeRule_t *rule, int f)
{
    const GArray *fields = g_hash_table_lookup(hash, rule);
    if (!fields)
        return FALSE;
    for (guint i = 0; i < fields->len; i++) {
        if (g_array_index(fields, int, i) == f)
            return TRUE;
    }
    return FALSE;
}
/******************************************************************************/
LOCAL void arkime_rules_defer_mark(GHashTable *hash, const ArkimeRule_t *rule, int f)
{
    if (arkime_rules_defer_has(hash, rule, f))
        return;
    GArray *fields = g_hash_table_lookup(hash, rule);
    if (!fields) {
        fields = g_array_new(FALSE, FALSE, sizeof(int));
        g_hash_table_insert(hash, (gpointer)rule, fields);
    }
    g_array_append_val(fields, f);
}
/******************************************************************************/
// A string field the rule requires and only triggers on values of, other than pos, -1 for none.
// Not one the rule was already moved out of the values of, it wouldn't be found by them.
LOCAL int arkime_rules_defer_field(const ArkimeRule_t *rule, int pos, const ArkimeRulesDeferState_t *state)
{
    const ArkimeRulesV2Trigger_t *triggers;
    const int num = arkime_rulesv2_triggers(rule->prog, &triggers);
    const int16_t *required;
    const int nrequired = arkime_rulesv2_required(rule->prog, &required);
    for (int q = 0; q < nrequired; q++) {
        const int f = required[q];
        if (f == pos || !ARKIME_FIELD_TYPE_IS_STR(config.fields[f]->type) || (f >= config.minInternalField && !config.fields[f]->getCb) ||
            arkime_rules_defer_has(state->removed, rule, f))
            continue;
        gboolean ok = FALSE;
        for (int u = 0; u < num; u++) {
            if (triggers[u].field != f)
                continue;
            ok = triggers[u].kind >= ARKIME_RULESV2_TRIGGER_STR && triggers[u].kind <= ARKIME_RULESV2_TRIGGER_CONTAINS;
            if (!ok)
                break;
        }
        if (ok)
            return f;
    }
    return -1;
}
/******************************************************************************/
// Index the rule by its necessary ip or port condition, FALSE when it has none that can be
LOCAL gboolean arkime_rules_defer_early(ArkimeRulesDefer_t *defer, ArkimeRule_t *rule, gboolean add)
{
    const ArkimeRulesV2Trigger_t *early;
    const int num = arkime_rulesv2_early(rule->prog, &early);
    if (num <= 0)
        return FALSE;
    for (int t = 0; t < num; t++) {
        const int f = early[t].field;
        if (!(early[t].kind == ARKIME_RULESV2_TRIGGER_CIDR && (f == srcIpField || f == dstIpField)) &&
            !(early[t].kind == ARKIME_RULESV2_TRIGGER_INT && (f == srcPortField || f == dstPortField)))
            return FALSE;
    }
    if (!add)
        return TRUE;

    for (int t = 0; t < num; t++) {
        const int f = early[t].field;
        GPtrArray *rules = NULL;
        if (early[t].kind == ARKIME_RULESV2_TRIGGER_CIDR) {
            const int side = f == dstIpField;
            if (!defer->tree4[side]) {
                defer->tree4[side] = New_Patricia(32);
                defer->tree6[side] = New_Patricia(128);
            }
            patricia_node_t *node = make_and_lookup(early[t].family == 4 ? defer->tree4[side] : defer->tree6[side], early[t].str);
            if (!node)
                continue;
            if (!node->data)
                node->data = g_ptr_array_new();
            rules = node->data;
        } else {
            const int side = f == dstPortField;
            if (!defer->ports[side])
                defer->ports[side] = g_hash_table_new_full(NULL, NULL, NULL, arkime_rules_free_array);
            rules = g_hash_table_lookup(defer->ports[side], GINT_TO_POINTER(early[t].imin));
            if (!rules) {
                rules = g_ptr_array_new();
                g_hash_table_insert(defer->ports[side], GINT_TO_POINTER(early[t].imin), rules);
            }
        }
        g_ptr_array_add(rules, rule);
    }
    return TRUE;
}
/******************************************************************************/
// Move the rules of values many rules share that can be found another way
LOCAL void arkime_rules_defer_build(int pos, ArkimeRulesDeferState_t *state)
{
    GHashTableIter iter;
    const char    *key;
    GPtrArray     *rules;

    g_hash_table_iter_init(&iter, loading.fieldsHash[pos]);
    while (g_hash_table_iter_next(&iter, (gpointer *)&key, (gpointer *)&rules)) {
        if (rules->len < ARKIME_RULES_DEFER_MIN)
            continue;

        ArkimeRulesDefer_t *defer = ARKIME_TYPE_ALLOC0(ArkimeRulesDefer_t);
        defer->rules = g_hash_table_new(NULL, NULL);
        guint o = 0;
        for (guint r = 0; r < rules->len; r++) {
            ArkimeRule_t *rule = g_ptr_array_index(rules, r);
            // An earlier deferral finds this rule by the values of pos, so it stays
            if (!rule->prog || arkime_rules_defer_has(state->relied, rule, pos)) {
                g_ptr_array_index(rules, o++) = rule;
                continue;
            }
            const int f = arkime_rules_defer_field(rule, pos, state);
            int i = 0;
            if (f >= 0) {
                for (i = 0; i < defer->nfields && defer->fields[i] != f; i++);
                if (i == defer->nfields && i < (int)G_N_ELEMENTS(defer->fields))
                    defer->fields[defer->nfields++] = f;
            }
            if (f >= 0 && i < defer->nfields) {
                g_hash_table_add(defer->rules, rule);
                arkime_rules_defer_mark(state->removed, rule, pos);
                arkime_rules_defer_mark(state->relied, rule, f);
            } else if (arkime_rules_defer_early(defer, rule, TRUE)) {
                arkime_rules_defer_mark(state->removed, rule, pos);
            } else {
                g_ptr_array_index(rules, o++) = rule;
            }
        }
        g_ptr_array_set_size(rules, o);

        if (!loading.fieldsDefer[pos])
            loading.fieldsDefer[pos] = g_hash_table_new_full(g_str_hash, g_str_equal, NULL, (GDestroyNotify)arkime_rules_defer_free);
        g_hash_table_insert(loading.fieldsDefer[pos], (gpointer)key, defer);
    }
}
/******************************************************************************/
LOCAL void arkime_rules_free(ArkimeRulesInfo_t *freeing)
{
    for (int i = 0; i < ARKIME_FIELDS_MAX; i++) {
        if (freeing->fieldsDefer[i]) {
            g_hash_table_destroy(freeing->fieldsDefer[i]);
        }
        if (freeing->fieldsHash[i]) {
            g_hash_table_destroy(freeing->fieldsHash[i]);
        }
        if (freeing->fieldsTree4[i]) {
            Destroy_Patricia(freeing->fieldsTree4[i], arkime_rules_free_array);
        }
        if (freeing->fieldsTree6[i]) {
            Destroy_Patricia(freeing->fieldsTree6[i], arkime_rules_free_array);
        }
        if (freeing->fieldsLits[i]) {
            arkime_rules_lits_free(freeing->fieldsLits[i]);
        }
        if (freeing->fieldsMatch[i]) {
            g_hash_table_destroy(freeing->fieldsMatch[i]);
        }
        if (freeing->fieldsAny[i]) {
            g_ptr_array_free(freeing->fieldsAny[i], TRUE);
        }
    }

    for (int t = 0; t < ARKIME_RULE_TYPE_NUM; t++) {
        arkime_rules_guards_free(freeing->guards[t]);
        if (!freeing->rules[t])
            continue;
        for (guint r = 0; r < freeing->rules[t]->len; r++) {
            ArkimeRule_t *rule = g_ptr_array_index(freeing->rules[t], r);

            g_free(rule->name);
            g_free(rule->filename);
            if (rule->bpf)
                g_free(rule->bpf);
            for (int d = 0; d < ARKIME_DLT_MAX; d++) {
                if (rule->bpfp[d])
                    arkime_rules_bpfp_free(rule->bpfp[d]);
            }

            arkime_field_ops_free(&rule->ops);
            g_free(rule->detectMessage);
            arkime_rulesv2_prog_free(rule->prog);
            ARKIME_TYPE_FREE(ArkimeRule_t, rule);
        }
        g_ptr_array_free(freeing->rules[t], TRUE);
    }

    ARKIME_TYPE_FREE(ArkimeRulesInfo_t, freeing);
}
/******************************************************************************/
/* Sigma rules, *.sigma.yml files. A rule for network traffic becomes an expression
 * rule with a detect: block, its Sigma fields mapped to Arkime fields, the rest are
 * skipped.
 */
/******************************************************************************/
typedef struct {
    const char *logsource;  // NULL for every log source, zeek for every zeek service
    const char *sigma;
    const char *arkime;
} ArkimeSigmaField_t;

LOCAL const ArkimeSigmaField_t sigmaFields[] = {
    {NULL,               "src_ip",                 "ip.src"},
    {NULL,               "dst_ip",                 "ip.dst"},
    {NULL,               "src_port",               "port.src"},
    {NULL,               "dst_port",               "port.dst"},
    {"zeek",             "id.orig_h",              "ip.src"},
    {"zeek",             "id.resp_h",              "ip.dst"},
    {"zeek",             "id.orig_p",              "port.src"},
    {"zeek",             "id.resp_p",              "port.dst"},
    {"zeek:conn",        "orig_bytes",             "databytes.src"},
    {"zeek:conn",        "resp_bytes",             "databytes.dst"},
    {"zeek:conn",        "orig_pkts",              "packets.src"},
    {"zeek:conn",        "resp_pkts",              "packets.dst"},
    {"zeek:conn",        "service",                "protocols.confirmed"},
    {"zeek:dns",         "query",                  "dns.query.host"},
    {"zeek:dns",         "qtype_name",             "dns.query.type"},
    {"zeek:dns",         "qclass_name",            "dns.query.class"},
    {"zeek:dns",         "rcode_name",             "dns.status"},
    {"zeek:http",        "host",                   "host.http"},
    {"zeek:http",        "uri",                    "http.uri"},
    {"zeek:http",        "method",                 "http.method"},
    {"zeek:http",        "user_agent",             "http.user-agent"},
    {"zeek:http",        "status_code",            "http.statuscode"},
    {"zeek:http",        "referrer",               "http.request.referer"},
    {"zeek:http",        "username",               "http.user"},
    {"zeek:http",        "request_body_len",       "http.bodylen.src"},
    {"zeek:http",        "response_body_len",      "http.bodylen.dst"},
    {"zeek:http",        "orig_mime_types",        "http.bodymagic"},
    {"zeek:http",        "resp_mime_types",        "http.bodymagic"},
    {"zeek:http",        "orig_filenames",         "http.filename"},
    {"zeek:http",        "resp_filenames",         "http.filename"},
    {"zeek:ssl",         "server_name",            "host.http"},
    {"zeek:ssl",         "cipher",                 "tls.cipher"},
    {"zeek:ssl",         "ja3",                    "tls.ja3"},
    {"zeek:ssl",         "ja3s",                   "tls.ja3s"},
    {"zeek:ssl",         "ja4",                    "tls.ja4"},
    {"zeek:ssl",         "next_protocol",          "tls.alpn"},
    {"zeek:ssl",         "subject",                "cert.subject.dn"},
    {"zeek:ssl",         "issuer",                 "cert.issuer.dn"},
    {"zeek:ssl",         "client_subject",         "clientcert.subject.dn"},
    {"zeek:ssl",         "client_issuer",          "clientcert.issuer.dn"},
    {"zeek:x509",        "san.dns",                "cert.alt"},
    {"zeek:x509",        "certificate.serial",     "cert.serial"},
    {"zeek:x509",        "certificate.key_length", "cert.keyLength"},
    {"zeek:x509",        "certificate.subject",    "cert.subject.dn"},
    {"zeek:x509",        "certificate.issuer",     "cert.issuer.dn"},
    {"zeek:kerberos",    "client",                 "krb5.cname"},
    {"zeek:kerberos",    "service",                "krb5.sname"},
    {"zeek:kerberos",    "cipher",                 "krb5.ticketEtype"},
    {"zeek:smb_files",   "name",                   "smb.fn"},
    {"zeek:smb_files",   "path",                   "smb.share"},
    {"zeek:smb_mapping", "path",                   "smb.share"},
    {"zeek:dce_rpc",     "endpoint",               "dcerpc.interface"},
    {"zeek:dce_rpc",     "operation",              "dcerpc.operation"},
    {"zeek:ftp",         "command",                "ftp.command"},
    {"zeek:ftp",         "arg",                    "ftp.filename"},
    {"zeek:ftp",         "reply_code",             "ftp.responseCode"},
    {"zeek:ftp",         "reply_msg",              "ftp.responseMsg"},
    {"zeek:smtp",        "mailfrom",               "email.src"},
    {"zeek:smtp",        "rcptto",                 "email.dst"},
    {"zeek:smtp",        "subject",                "email.subject"},
    {"zeek:smtp",        "helo",                   "email.smtp-hello"},
    {"zeek:smtp",        "user_agent",             "email.x-mailer"},
    {"zeek:ssh",         "client",                 "ssh.ver.src"},
    {"zeek:ssh",         "server",                 "ssh.ver.dst"},
    {"zeek:ssh",         "hassh",                  "ssh.hassh"},
    {"zeek:ssh",         "hasshServer",            "ssh.hasshServer"},
    {"zeek:ssh",         "cipher_alg",             "ssh.cipher"},
    {"zeek:ssh",         "mac_alg",                "ssh.mac"},
    {"zeek:ssh",         "kex_alg",                "ssh.kex"},
    {"zeek:ssh",         "host_key_alg",           "ssh.hostKeyAlg"},
    {"zeek:rdp",         "client_name",            "rdp.client-name"},
    {"zeek:rdp",         "keyboard_layout",        "rdp.keyboard-layout"},
    {"dns",              "query",                  "dns.query.host"},
    {"dns",              "record_type",            "dns.query.type"},
    {"proxy",            "c-uri",                  "http.uri"},
    {"proxy",            "c-uri-query",            "http.uri"},
    {"proxy",            "c-uri-stem",             "http.uri.path"},
    {"proxy",            "cs-uri",                 "http.uri"},
    {"proxy",            "cs-uri-query",           "http.uri"},
    {"proxy",            "cs-uri-stem",            "http.uri.path"},
    {"proxy",            "c-useragent",            "http.user-agent"},
    {"proxy",            "cs-host",                "host.http"},
    {"proxy",            "r-dns",                  "host.http"},
    {"proxy",            "cs-method",              "http.method"},
    {"proxy",            "sc-status",              "http.statuscode"},
    {"proxy",            "cs-referrer",            "http.request.referer"},
    {"proxy",            "c-ip",                   "ip.src"},
    {"webserver",        "cs-uri",                 "http.uri"},
    {"webserver",        "cs-uri-query",           "http.uri"},
    {"webserver",        "cs-uri-stem",            "http.uri.path"},
    {"webserver",        "cs-method",              "http.method"},
    {"webserver",        "sc-status",              "http.statuscode"},
    {"webserver",        "cs-user-agent",          "http.user-agent"},
    {"webserver",        "cs-referer",             "http.request.referer"},
    {"webserver",        "cs-host",                "host.http"},
    {"webserver",        "c-ip",                   "ip.src"}
};

// The later saves of a long session keep its protocols but not its request, so a web rule needs one or "no user agent" matches them.
// Not protocols.confirmed, malware calling a C2 that no longer answers should still match
#define SIGMA_HTTP "protocols == [http,http2] && http.method == EXISTS!"
// A proxy's log only has inside clients, so an outside scan of a server isn't in one
#define SIGMA_PROXY "ip.src == $internal && " SIGMA_HTTP
// The server has to answer, or scans of a port match
#define SIGMA_CONFIRMED(protocol) "protocols.confirmed == " protocol
// These rules are for a server's own log, which doesn't have a scanner's request to something that never answers
#define SIGMA_WEBSERVER SIGMA_CONFIRMED("[http,http2]") " && http.method == EXISTS!"
LOCAL const char *sigmaProtocols[][2] = {
    {"proxy",            SIGMA_PROXY},
    {"webserver",        SIGMA_WEBSERVER},
    {"dns",              SIGMA_CONFIRMED("dns")},
    {"zeek:http",        SIGMA_HTTP},
    {"zeek:dns",         SIGMA_CONFIRMED("dns")},
    {"zeek:ssl",         SIGMA_CONFIRMED("tls")},
    {"zeek:x509",        SIGMA_CONFIRMED("tls")},
    {"zeek:kerberos",    SIGMA_CONFIRMED("krb5")},
    {"zeek:smb_files",   SIGMA_CONFIRMED("smb")},
    {"zeek:smb_mapping", SIGMA_CONFIRMED("smb")},
    {"zeek:dce_rpc",     SIGMA_CONFIRMED("dcerpc")},
    {"zeek:ftp",         SIGMA_CONFIRMED("ftp")},
    {"zeek:smtp",        SIGMA_CONFIRMED("smtp")},
    {"zeek:ssh",         SIGMA_CONFIRMED("ssh")},
    {"zeek:rdp",         SIGMA_CONFIRMED("rdp")}
};

// Zeek service names that Arkime calls something else, ipProtocol 0 is any
LOCAL const struct {
    const char *zeek;
    const char *arkime;
    int         ipProtocol;
} zeekServiceNames[] = {
    {"ssl",              "tls",    0},
    {"krb",              "krb5",   IPPROTO_UDP},
    {"krb_tcp",          "krb5",   IPPROTO_TCP},
    {"ldap_udp",         "ldap",   IPPROTO_UDP},
    {"ldap_tcp",         "ldap",   IPPROTO_TCP},
    {"dce_rpc",          "dcerpc", 0},
    {"xmpp",             "jabber", 0},
    {"rfb",              "vnc",    0}
};

const char *arkime_zeek_service_to_protocol(const char *service)
{
    for (guint i = 0; i < G_N_ELEMENTS(zeekServiceNames); i++) {
        if (strcmp(service, zeekServiceNames[i].zeek) == 0)
            return zeekServiceNames[i].arkime;
    }
    return service;
}

const char *arkime_zeek_service_from_protocol(const char *protocol, int ipProtocol)
{
    for (guint i = 0; i < G_N_ELEMENTS(zeekServiceNames); i++) {
        if (strcmp(protocol, zeekServiceNames[i].arkime) == 0 &&
            (zeekServiceNames[i].ipProtocol == 0 || zeekServiceNames[i].ipProtocol == ipProtocol))
            return zeekServiceNames[i].zeek;
    }
    return protocol;
}

// Zeek dce_rpc endpoints that dcerpc.interface calls something else
LOCAL const struct {
    const char *zeek;
    const char *arkime;
} sigmaZeekEndpoints[] = {
    {"BackupKey",             "bkrp"},
    {"efsrpc",                "efsr"},
    {"efsrpc2",               "efsrpc"},
    {"eventlog",              "even"},
    {"exchange_mapi",         "mapi"},
    {"FileServerVssAgent",    "fsrvp"},
    {"FrsTransport",          "frs2"},
    {"IEventService",         "even6"},
    {"IObjectExporter",       "ioxidresolver"},
    {"IRemoteSCMActivator",   "isystemactivator"},
    {"IRemoteWinspool",       "par"},
    {"ITaskSchedulerService", "itaskscheduler"},
    {"IWbemServices",         "wmi"},
    {"msgsvcsend",            "msrp"},
    {"netdfs",                "dfsnm"},
    {"spoolss",               "rprn"}
};

LOCAL const char *arkime_sigma_zeek_endpoint(const char *endpoint)
{
    for (guint i = 0; i < G_N_ELEMENTS(sigmaZeekEndpoints); i++) {
        if (g_ascii_strcasecmp(endpoint, sigmaZeekEndpoints[i].zeek) == 0)
            return sigmaZeekEndpoints[i].arkime;
    }
    return endpoint;
}

LOCAL const char *sigmaZeekServices[] = {"conn", "dns", "http", "ssl", "x509", "kerberos", "smb_files", "smb_mapping", "dce_rpc", "ftp", "smtp", "ssh", "rdp", NULL};
LOCAL const char *sigmaCategories[] = {"dns", "proxy", "webserver", "firewall", NULL};
LOCAL const char *sigmaEndpoints[] = {"windows", "linux", "macos", NULL};
LOCAL GHashTable *sigmaConfigFields;

typedef struct {
    YamlNode_t *detection;
    char      **tokens;
    GHashTable *selections;
    char       *error;
    int         pos;
    gboolean    clientCert;  // converting zeek:x509 for the client's certs
    char        logsource[64];
} ArkimeSigma_t;

#define SIGMA_PEEK_IS(s) (sigma->tokens[sigma->pos] && strcmp(sigma->tokens[sigma->pos], s) == 0)
/******************************************************************************/
LOCAL gboolean arkime_sigma_fail(ArkimeSigma_t *sigma, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
LOCAL gboolean arkime_sigma_fail(ArkimeSigma_t *sigma, const char *fmt, ...)
{
    if (!sigma->error) {
        va_list args;
        va_start(args, fmt);
        sigma->error = g_strdup_vprintf(fmt, args);
        va_end(args);
    }
    return FALSE;
}
/******************************************************************************/
LOCAL gboolean arkime_sigma_logsource(ArkimeSigma_t *sigma, YamlNode_t *doc)
{
    const char *product = arkime_rules_parser_get_value(doc, "logsource:product");
    const char *service = arkime_rules_parser_get_value(doc, "logsource:service");
    const char *category = arkime_rules_parser_get_value(doc, "logsource:category");

    if (product && strcmp(product, "zeek") == 0) {
        if (service && !g_strv_contains(sigmaZeekServices, service))
            return arkime_sigma_fail(sigma, "zeek service %s isn't supported", service);
        snprintf(sigma->logsource, sizeof(sigma->logsource), "zeek%s%s", service ? ":" : "", service ? service : "");
        return TRUE;
    }

    if (category && g_strv_contains(sigmaCategories, category) && (!product || !g_strv_contains(sigmaEndpoints, product))) {
        snprintf(sigma->logsource, sizeof(sigma->logsource), "%s", category);
        return TRUE;
    }

    return arkime_sigma_fail(sigma, "log source %s/%s/%s isn't network traffic", product ? product : "", category ? category : "", service ? service : "");
}
/******************************************************************************/
LOCAL int arkime_sigma_field(ArkimeSigma_t *sigma, const char *name)
{
    const char *exp = sigmaConfigFields ? g_hash_table_lookup(sigmaConfigFields, name) : NULL;
    for (guint i = 0; !exp && i < G_N_ELEMENTS(sigmaFields); i++) {
        const ArkimeSigmaField_t *field = &sigmaFields[i];
        if (strcmp(field->sigma, name) != 0)
            continue;
        if (!field->logsource || strcmp(field->logsource, sigma->logsource) == 0 ||
            (strcmp(field->logsource, "zeek") == 0 && strncmp(sigma->logsource, "zeek", 4) == 0))
            exp = field->arkime;
    }

    if (!exp) {
        arkime_sigma_fail(sigma, "field %s has no Arkime field, add it to [sigma-fields]", name);
        return -1;
    }

    if (sigma->clientCert && strncmp(exp, "cert.", 5) == 0) {
        char clientExp[200];
        snprintf(clientExp, sizeof(clientExp), "client%s", exp);
        const int clientPos = arkime_field_by_exp_ignore_error(clientExp);
        if (clientPos >= 0)
            return clientPos;
    }

    const int pos = arkime_field_by_exp_ignore_error(exp);
    if (pos < 0)
        arkime_sigma_fail(sigma, "field %s is %s, which capture doesn't have", name, exp);
    return pos;
}
/******************************************************************************/
LOCAL gboolean arkime_sigma_null(const char *value)
{
    return !value || !*value || strcmp(value, "null") == 0 || strcmp(value, "~") == 0;
}
/******************************************************************************/
// The values of a field, a NULL value for a null
LOCAL GPtrArray *arkime_sigma_values(const YamlNode_t *node)
{
    GPtrArray *values = g_ptr_array_new();
    if (!node->values) {
        g_ptr_array_add(values, arkime_sigma_null(node->value) ? NULL : node->value);
        return values;
    }

    for (guint i = 0; i < node->values->len; i++) {
        const YamlNode_t *kid = g_ptr_array_index(node->values, i);
        if (kid->value != YAML_NODE_SEQUENCE_VALUE) {
            g_ptr_array_free(values, TRUE);
            return NULL;
        }
        g_ptr_array_add(values, arkime_sigma_null(kid->key) ? NULL : kid->key);
    }
    return values;
}
/******************************************************************************/
// chars has the value and mask has a W for each * or ? wildcard and an L for each literal
LOCAL void arkime_sigma_pattern(const char *value, int len, gboolean wildcards, GString *chars, GString *mask)
{
    for (int i = 0; i < len; i++) {
        if (wildcards && value[i] == '\\' && i + 1 < len && strchr("*?\\", value[i + 1])) {
            i++;
            g_string_append_c(chars, value[i]);
            g_string_append_c(mask, 'L');
        } else {
            g_string_append_c(chars, value[i]);
            g_string_append_c(mask, wildcards && (value[i] == '*' || value[i] == '?') ? 'W' : 'L');
        }
    }
}
/******************************************************************************/
LOCAL void arkime_sigma_regex_char(GString *out, char c)
{
    if ((unsigned char)c < 0x80 && !g_ascii_isalnum(c) && c != '_')
        g_string_append_c(out, '\\');
    g_string_append_c(out, c);
}
/******************************************************************************/
// A quoted wildcard value when the expression can match it the way Sigma would, otherwise a regex
LOCAL void arkime_sigma_string(GString *out, const char *exp, const GString *chars, const GString *mask, gboolean foldsCase, gboolean cased)
{
    gboolean onlyStars = TRUE;
    gboolean needRegex = FALSE;
    for (gsize i = 0; i < chars->len; i++) {
        const char c = chars->str[i];
        if (mask->str[i] == 'W') {
            if (c == '?') {
                needRegex = TRUE;
                onlyStars = FALSE;
            }
            continue;
        }
        onlyStars = FALSE;
        if (c == '*' || c == '?' || (!foldsCase && !cased && g_ascii_isalpha(c)))
            needRegex = TRUE;
    }

    if (onlyStars) {
        g_string_append_printf(out, "%s == EXISTS!", exp);
        return;
    }

    if (!needRegex) {
        g_string_append_printf(out, "%s == \"", exp);
        for (gsize i = 0; i < chars->len; i++) {
            if (chars->str[i] == '"' || chars->str[i] == '\\')
                g_string_append_c(out, '\\');
            g_string_append_c(out, chars->str[i]);
        }
        g_string_append_c(out, '"');
        return;
    }

    g_string_append_printf(out, "%s == /(?%ss)", exp, cased ? "" : "i");
    for (gsize i = 0; i < chars->len; i++) {
        if (mask->str[i] == 'W')
            g_string_append(out, chars->str[i] == '*' ? ".*" : ".");
        else
            arkime_sigma_regex_char(out, chars->str[i]);
    }
    g_string_append_c(out, '/');
}
/******************************************************************************/
enum { SIGMA_EQ, SIGMA_CONTAINS, SIGMA_STARTS, SIGMA_ENDS };
typedef struct {
    const char *cmp;
    GString    *reFlags;
    int         match;
    uint8_t     all, re, cidr, exists, cased, base64, expand;
} ArkimeSigmaMods_t;

/******************************************************************************/
LOCAL void arkime_sigma_string_value(GString *out, const char *exp, const char *value, int len, gboolean wildcards, const ArkimeSigmaMods_t *mods, gboolean foldsCase)
{
    GString *chars = g_string_new(NULL);
    GString *mask = g_string_new(NULL);

    if (mods->match == SIGMA_CONTAINS || mods->match == SIGMA_ENDS) {
        if (!wildcards || value[0] != '*') {
            g_string_append_c(chars, '*');
            g_string_append_c(mask, 'W');
        }
    }
    arkime_sigma_pattern(value, len, wildcards, chars, mask);
    if (mods->match == SIGMA_CONTAINS || mods->match == SIGMA_STARTS) {
        if (!wildcards || len == 0 || value[len - 1] != '*' || (len > 1 && value[len - 2] == '\\')) {
            g_string_append_c(chars, '*');
            g_string_append_c(mask, 'W');
        }
    }

    // base64 is case sensitive
    arkime_sigma_string(out, exp, chars, mask, foldsCase, mods->cased || mods->base64);
    g_string_free(chars, TRUE);
    g_string_free(mask, TRUE);
}
/******************************************************************************/
LOCAL gboolean arkime_sigma_value(ArkimeSigma_t *sigma, GString *out, const char *exp, int pos, const char *value, const ArkimeSigmaMods_t *mods)
{
    const ArkimeFieldInfo_t *info = config.fields[pos];

    if (info->cntForPos || ARKIME_FIELD_TYPE_IS_INT(info->type)) {
        if (mods->match != SIGMA_EQ || mods->re || mods->cidr || mods->base64)
            return arkime_sigma_fail(sigma, "%s is a number, it only supports lt, lte, gt and gte", exp);
        char *end;
        g_ascii_strtoll(value, &end, 10);
        if (!*value || *end)
            return arkime_sigma_fail(sigma, "%s is a number, not %s", exp, value);
        g_string_append_printf(out, "%s %s %s", exp, mods->cmp ? mods->cmp : "==", value);
        return TRUE;
    }

    if (mods->cmp)
        return arkime_sigma_fail(sigma, "%s isn't a number for lt, lte, gt or gte", exp);

    // A %name% placeholder is the system ip shortcut of that name
    if (mods->expand) {
        const size_t len = strlen(value);
        if (!ARKIME_FIELD_TYPE_IS_IP(info->type))
            return arkime_sigma_fail(sigma, "%s isn't an ip field, expand only works with ip shortcuts", exp);
        if (mods->match != SIGMA_EQ || mods->re || mods->base64 || len < 3 || value[0] != '%' || value[len - 1] != '%' ||
            strspn(value + 1, "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-.") != len - 2)
            return arkime_sigma_fail(sigma, "%s expand needs a %%name%% placeholder, not %s", exp, value);
        g_string_append_printf(out, "%s == $%.*s", exp, (int)len - 2, value + 1);
        return TRUE;
    }

    if (ARKIME_FIELD_TYPE_IS_IP(info->type)) {
        if (mods->match != SIGMA_EQ || mods->re || mods->base64 || strspn(value, "0123456789abcdefABCDEF:./") != strlen(value))
            return arkime_sigma_fail(sigma, "%s is an ip, it needs an ip or a cidr, not %s", exp, value);
        g_string_append_printf(out, "%s == %s", exp, value);
        return TRUE;
    }

    if (!ARKIME_FIELD_TYPE_IS_STR(info->type))
        return arkime_sigma_fail(sigma, "%s isn't a string, number or ip field", exp);

    if (mods->cidr)
        return arkime_sigma_fail(sigma, "%s isn't an ip for cidr", exp);

    const gboolean foldsCase = info->strKind != ARKIME_FIELD_STRKIND_NORMAL;

    // Sigma regex isn't anchored and is case sensitive, but capture lowercases or uppercases some fields
    if (mods->re) {
        g_string_append_printf(out, "%s == /(?s:.*)(?%s%s:", exp, foldsCase && !strchr(mods->reFlags->str, 'i') ? "i" : "", mods->reFlags->str);
        for (const char *c = value; *c; c++) {
            if (*c == '\\' && c[1]) {
                g_string_append_c(out, *c++);
                g_string_append_c(out, *c);
            } else if (*c == '/') {
                g_string_append(out, "\\/");
            } else {
                g_string_append_c(out, *c);
            }
        }
        g_string_append(out, ")(?s:.*)/");
        return TRUE;
    }

    if (!mods->base64) {
        arkime_sigma_string_value(out, exp, value, strlen(value), TRUE, mods, foldsCase);
        return TRUE;
    }

    if (mods->base64 == 1) {
        char *b64 = g_base64_encode((const guchar *)value, strlen(value));
        arkime_sigma_string_value(out, exp, b64, strlen(b64), FALSE, mods, foldsCase);
        g_free(b64);
        return TRUE;
    }

    // base64offset, the value's base64 at each of the three byte offsets with the edges that change trimmed
    const int len = strlen(value);
    const int starts[] = {0, 2, 3};
    const int ends[] = {0, 3, 2};
    g_string_append_c(out, '(');
    for (int i = 0; i < 3; i++) {
        char *buf = g_strdup_printf("%.*s%s", i, "  ", value);
        char *b64 = g_base64_encode((const guchar *)buf, len + i);
        const int b64Len = strlen(b64) - ends[(len + i) % 3] - starts[i];
        if (i)
            g_string_append(out, " || ");
        if (b64Len > 0)
            arkime_sigma_string_value(out, exp, b64 + starts[i], b64Len, FALSE, mods, foldsCase);
        else
            g_string_append_printf(out, "%s == EXISTS!", exp);
        g_free(b64);
        g_free(buf);
    }
    g_string_append_c(out, ')');
    return TRUE;
}
/******************************************************************************/
LOCAL gboolean arkime_sigma_mods(ArkimeSigma_t *sigma, char **parts, ArkimeSigmaMods_t *mods)
{
    for (int p = 1; parts[p]; p++) {
        const char *m = parts[p];
        if (strcmp(m, "contains") == 0)
            mods->match = SIGMA_CONTAINS;
        else if (strcmp(m, "startswith") == 0)
            mods->match = SIGMA_STARTS;
        else if (strcmp(m, "endswith") == 0)
            mods->match = SIGMA_ENDS;
        else if (strcmp(m, "all") == 0)
            mods->all = 1;
        else if (strcmp(m, "re") == 0)
            mods->re = 1;
        else if (mods->re && (strcmp(m, "i") == 0 || strcmp(m, "m") == 0 || strcmp(m, "s") == 0)) {
            if (!strchr(mods->reFlags->str, m[0]))
                g_string_append(mods->reFlags, m);
        } else if (strcmp(m, "cidr") == 0)
            mods->cidr = 1;
        else if (strcmp(m, "exists") == 0)
            mods->exists = 1;
        else if (strcmp(m, "cased") == 0)
            mods->cased = 1;
        else if (strcmp(m, "base64") == 0)
            mods->base64 = 1;
        else if (strcmp(m, "expand") == 0)
            mods->expand = 1;
        else if (strcmp(m, "base64offset") == 0)
            mods->base64 = 2;
        else if (strcmp(m, "lt") == 0)
            mods->cmp = "<";
        else if (strcmp(m, "lte") == 0)
            mods->cmp = "<=";
        else if (strcmp(m, "gt") == 0)
            mods->cmp = ">";
        else if (strcmp(m, "gte") == 0)
            mods->cmp = ">=";
        else
            return arkime_sigma_fail(sigma, "modifier %s isn't supported", m);
    }
    return TRUE;
}
/******************************************************************************/
// zeek:x509 client_cert is which side's certs are being converted, both sides are
// checked to exist so != EXISTS! is never true
LOCAL gboolean arkime_sigma_client_cert(ArkimeSigma_t *sigma, const YamlNode_t *node, GString *out)
{
    const char *value = node->value;
    if (!value || (g_ascii_strcasecmp(value, "true") != 0 && g_ascii_strcasecmp(value, "false") != 0))
        return arkime_sigma_fail(sigma, "client_cert needs true or false");
    g_string_append_printf(out, "%s %s EXISTS!", sigma->clientCert ? "clientcert.hash" : "cert.hash",
                           (g_ascii_strcasecmp(value, "true") == 0) == sigma->clientCert ? "==" : "!=");
    return TRUE;
}
/******************************************************************************/
// One field: value entry of a selection
LOCAL gboolean arkime_sigma_entry(ArkimeSigma_t *sigma, const YamlNode_t *node, GString *out)
{
    if (strcmp(node->key, "client_cert") == 0 && strcmp(sigma->logsource, "zeek:x509") == 0)
        return arkime_sigma_client_cert(sigma, node, out);

    char             **parts = g_strsplit(node->key, "|", 0);
    ArkimeSigmaMods_t  mods;
    GPtrArray         *values = NULL;
    gboolean           ok = FALSE;

    memset(&mods, 0, sizeof(mods));
    mods.reFlags = g_string_new(NULL);

    if (!parts[0] || !*parts[0]) {
        arkime_sigma_fail(sigma, "a selection has an empty field");
        goto done;
    }
    if (!arkime_sigma_mods(sigma, parts, &mods))
        goto done;

    const int pos = arkime_sigma_field(sigma, parts[0]);
    if (pos < 0)
        goto done;
    const char *exp = config.fields[pos]->expression;

    values = arkime_sigma_values(node);
    if (!values || values->len == 0) {
        arkime_sigma_fail(sigma, "%s needs a value or a list of values", parts[0]);
        goto done;
    }

    if (mods.exists) {
        const char *value = g_ptr_array_index(values, 0);
        if (values->len != 1 || !value || (strcmp(value, "true") != 0 && strcmp(value, "false") != 0)) {
            arkime_sigma_fail(sigma, "%s|exists needs true or false", parts[0]);
            goto done;
        }
        g_string_append_printf(out, "%s %s EXISTS!", exp, value[0] == 't' ? "==" : "!=");
        ok = TRUE;
        goto done;
    }

    if (values->len > 1)
        g_string_append_c(out, '(');
    for (guint v = 0; v < values->len; v++) {
        const char *value = g_ptr_array_index(values, v);
        if (v)
            g_string_append(out, mods.all ? " && " : " || ");
        if (value && strcmp(exp, "protocols.confirmed") == 0)
            value = arkime_zeek_service_to_protocol(value);
        if (value && strcmp(parts[0], "endpoint") == 0 && strcmp(sigma->logsource, "zeek:dce_rpc") == 0)
            value = arkime_sigma_zeek_endpoint(value);
        if (!value)
            g_string_append_printf(out, "%s != EXISTS!", exp);
        else if (!arkime_sigma_value(sigma, out, exp, pos, value, &mods))
            goto done;
    }
    if (values->len > 1)
        g_string_append_c(out, ')');
    ok = TRUE;

done:
    if (values)
        g_ptr_array_free(values, TRUE);
    g_string_free(mods.reFlags, TRUE);
    g_strfreev(parts);
    return ok;
}
/******************************************************************************/
// The parser keeps no sequence flag, a sequence's kids are scalars or keyed by their index
LOCAL gboolean arkime_sigma_is_seq(const YamlNode_t *node)
{
    char str[12];
    for (guint i = 0; i < node->values->len; i++) {
        const YamlNode_t *kid = g_ptr_array_index(node->values, i);
        snprintf(str, sizeof(str), "%u", i);
        if (kid->value != YAML_NODE_SEQUENCE_VALUE && (kid->value || strcmp(kid->key, str) != 0))
            return FALSE;
    }
    return node->values->len > 0;
}
/******************************************************************************/
LOCAL gboolean arkime_sigma_map(ArkimeSigma_t *sigma, const YamlNode_t *map, GString *out)
{
    if (map->value || !map->values->len || arkime_sigma_is_seq(map))
        return arkime_sigma_fail(sigma, "selection %s isn't a map of fields to values", map->key);

    if (map->values->len > 1)
        g_string_append_c(out, '(');
    for (guint i = 0; i < map->values->len; i++) {
        if (i)
            g_string_append(out, " && ");
        if (!arkime_sigma_entry(sigma, g_ptr_array_index(map->values, i), out))
            return FALSE;
    }
    if (map->values->len > 1)
        g_string_append_c(out, ')');
    return TRUE;
}
/******************************************************************************/
LOCAL const char *arkime_sigma_selection(ArkimeSigma_t *sigma, const char *name)
{
    const char *cached = g_hash_table_lookup(sigma->selections, name);
    if (cached)
        return cached;

    const YamlNode_t *node = arkime_rules_parser_get(sigma->detection, name);
    if (!node || strcmp(name, "condition") == 0 || strcmp(name, "timeframe") == 0) {
        arkime_sigma_fail(sigma, "condition has %s, which isn't a selection", name);
        return NULL;
    }
    if (node->value) {
        arkime_sigma_fail(sigma, "selection %s is a keyword search, which isn't supported", name);
        return NULL;
    }

    GString *out = g_string_new(NULL);
    gboolean ok;
    if (arkime_sigma_is_seq(node)) {
        // A list of maps, any of them
        ok = TRUE;
        g_string_append_c(out, '(');
        for (guint i = 0; ok && i < node->values->len; i++) {
            const YamlNode_t *kid = g_ptr_array_index(node->values, i);
            if (kid->value == YAML_NODE_SEQUENCE_VALUE) {
                ok = arkime_sigma_fail(sigma, "selection %s is a keyword search, which isn't supported", name);
                break;
            }
            if (i)
                g_string_append(out, " || ");
            ok = arkime_sigma_map(sigma, kid, out);
        }
        g_string_append_c(out, ')');
    } else {
        ok = arkime_sigma_map(sigma, node, out);
    }

    if (!ok) {
        g_string_free(out, TRUE);
        return NULL;
    }
    char *expression = g_string_free(out, FALSE);
    g_hash_table_insert(sigma->selections, g_strdup(name), expression);
    return expression;
}
/******************************************************************************/
LOCAL gboolean arkime_sigma_or(ArkimeSigma_t *sigma, GString *out);

LOCAL gboolean arkime_sigma_of(ArkimeSigma_t *sigma, gboolean all, GString *out)
{
    const char *pattern = sigma->tokens[sigma->pos];
    if (!pattern)
        return arkime_sigma_fail(sigma, "condition needs a selection after of");
    sigma->pos++;

    const gboolean them = strcmp(pattern, "them") == 0;
    int n = 0;
    g_string_append_c(out, '(');
    for (guint i = 0; i < sigma->detection->values->len; i++) {
        const char *key = ((YamlNode_t *)g_ptr_array_index(sigma->detection->values, i))->key;
        if (strcmp(key, "condition") == 0 || strcmp(key, "timeframe") == 0)
            continue;
        if (them ? key[0] == '_' : !g_pattern_match_simple(pattern, key))
            continue;
        const char *expression = arkime_sigma_selection(sigma, key);
        if (!expression)
            return FALSE;
        if (n++)
            g_string_append(out, all ? " && " : " || ");
        g_string_append_printf(out, "(%s)", expression);
    }
    g_string_append_c(out, ')');

    if (!n)
        return arkime_sigma_fail(sigma, "condition's %s matches no selections", pattern);
    return TRUE;
}
/******************************************************************************/
LOCAL gboolean arkime_sigma_primary(ArkimeSigma_t *sigma, GString *out)
{
    const char *tok = sigma->tokens[sigma->pos];
    if (!tok)
        return arkime_sigma_fail(sigma, "condition ends early");
    sigma->pos++;

    if (strcmp(tok, "(") == 0) {
        g_string_append_c(out, '(');
        if (!arkime_sigma_or(sigma, out))
            return FALSE;
        if (!SIGMA_PEEK_IS(")"))
            return arkime_sigma_fail(sigma, "condition is missing a )");
        sigma->pos++;
        g_string_append_c(out, ')');
        return TRUE;
    }

    if ((strcmp(tok, "1") == 0 || strcmp(tok, "any") == 0 || strcmp(tok, "all") == 0) && SIGMA_PEEK_IS("of")) {
        sigma->pos++;
        return arkime_sigma_of(sigma, tok[0] == 'a' && tok[1] == 'l', out);
    }

    if (strcmp(tok, "|") == 0)
        return arkime_sigma_fail(sigma, "aggregations aren't supported");
    if (strcmp(tok, ")") == 0 || strcmp(tok, "and") == 0 || strcmp(tok, "or") == 0 || strcmp(tok, "of") == 0 || g_ascii_isdigit(tok[0]))
        return arkime_sigma_fail(sigma, "condition has %s where a selection should be", tok);

    const char *expression = arkime_sigma_selection(sigma, tok);
    if (!expression)
        return FALSE;
    g_string_append_printf(out, "(%s)", expression);
    return TRUE;
}
/******************************************************************************/
LOCAL gboolean arkime_sigma_not(ArkimeSigma_t *sigma, GString *out)
{
    if (SIGMA_PEEK_IS("not")) {
        sigma->pos++;
        g_string_append_c(out, '!');
        return arkime_sigma_not(sigma, out);
    }
    return arkime_sigma_primary(sigma, out);
}
/******************************************************************************/
LOCAL gboolean arkime_sigma_and(ArkimeSigma_t *sigma, GString *out)
{
    if (!arkime_sigma_not(sigma, out))
        return FALSE;
    while (SIGMA_PEEK_IS("and")) {
        sigma->pos++;
        g_string_append(out, " && ");
        if (!arkime_sigma_not(sigma, out))
            return FALSE;
    }
    return TRUE;
}
/******************************************************************************/
LOCAL gboolean arkime_sigma_or(ArkimeSigma_t *sigma, GString *out)
{
    if (!arkime_sigma_and(sigma, out))
        return FALSE;
    while (SIGMA_PEEK_IS("or")) {
        sigma->pos++;
        g_string_append(out, " || ");
        if (!arkime_sigma_and(sigma, out))
            return FALSE;
    }
    return TRUE;
}
/******************************************************************************/
LOCAL gboolean arkime_sigma_condition(ArkimeSigma_t *sigma, const char *condition, GString *out)
{
    GPtrArray *tokens = g_ptr_array_new();
    for (const char *c = condition; *c;) {
        if (g_ascii_isspace(*c)) {
            c++;
            continue;
        }
        const char *start = c;
        if (strchr("()|", *c))
            c++;
        else {
            while (*c && !g_ascii_isspace(*c) && !strchr("()|", *c))
                c++;
        }
        g_ptr_array_add(tokens, g_strndup(start, c - start));
    }
    g_ptr_array_add(tokens, NULL);
    sigma->tokens = (char **)g_ptr_array_free(tokens, FALSE);
    sigma->pos = 0;

    gboolean ok = arkime_sigma_or(sigma, out);
    if (ok && sigma->tokens[sigma->pos])
        ok = arkime_sigma_fail(sigma, strcmp(sigma->tokens[sigma->pos], "|") == 0 ? "aggregations aren't supported" : "condition has an extra %s", sigma->tokens[sigma->pos]);

    g_strfreev(sigma->tokens);
    sigma->tokens = NULL;
    return ok;
}
/******************************************************************************/
// The condition, or each of a list of them
LOCAL void arkime_sigma_conditions(ArkimeSigma_t *sigma, const YamlNode_t *condition, GString *expression)
{
    if (condition->value) {
        arkime_sigma_condition(sigma, condition->value, expression);
        return;
    }
    for (guint i = 0; !sigma->error && i < condition->values->len; i++) {
        const YamlNode_t *kid = g_ptr_array_index(condition->values, i);
        if (kid->value != YAML_NODE_SEQUENCE_VALUE) {
            arkime_sigma_fail(sigma, "condition isn't a string or a list of strings");
            break;
        }
        g_string_append(expression, i ? " || (" : "(");
        arkime_sigma_condition(sigma, kid->key, expression);
        g_string_append_c(expression, ')');
    }
}
/******************************************************************************/
// A copy without the ; a detect: value can't have or line breaks, at most max bytes
LOCAL char *arkime_sigma_clean(const char *str, int max)
{
    char *out = g_strdup(str);
    for (char *c = out; *c; c++) {
        if (*c == ';')
            *c = ',';
        else if (*c == '\n' || *c == '\r' || *c == '\t')
            *c = ' ';
    }
    g_strstrip(out);
    if ((int)strlen(out) > max) {
        const char *end = out + max;
        g_utf8_validate(out, max, &end);
        out[end - out] = 0;
    }
    return out;
}
/******************************************************************************/
LOCAL YamlNode_t *arkime_sigma_node(YamlNode_t *parent, const char *key, char *value)
{
    YamlNode_t *node = ARKIME_TYPE_ALLOC0(YamlNode_t);
    node->key = g_strdup(key);
    node->value = value;
    if (!value)
        node->values = g_ptr_array_new_with_free_func((GDestroyNotify)arkime_rules_parser_free_node);
    if (parent)
        g_ptr_array_add(parent->values, node);
    return node;
}
/******************************************************************************/
LOCAL char *arkime_sigma_tags(YamlNode_t *doc, const char *prefix, const char *upper)
{
    const GPtrArray *tags = arkime_rules_parser_get_values(doc, "tags");
    GString *out = g_string_new(NULL);
    const int plen = strlen(prefix);
    for (guint i = 0; tags && i < tags->len; i++) {
        const YamlNode_t *tag = g_ptr_array_index(tags, i);
        if (tag->value != YAML_NODE_SEQUENCE_VALUE || g_ascii_strncasecmp(tag->key, prefix, plen) != 0 || !g_ascii_isdigit(tag->key[plen]))
            continue;
        if (strspn(tag->key + plen, "0123456789.-") != strlen(tag->key + plen))
            continue;
        g_string_append_printf(out, "%s%s%s", out->len ? "," : "", upper, tag->key + plen);
    }
    return g_string_free(out, out->len == 0);
}
/******************************************************************************/
// The rule a Sigma rule becomes, NULL with why in error if it can't be
LOCAL YamlNode_t *arkime_sigma_convert(const char *filename, YamlNode_t *doc, char **error)
{
    ArkimeSigma_t sigma;
    memset(&sigma, 0, sizeof(sigma));

    const char *title = arkime_rules_parser_get_value(doc, "title");
    const char *status = arkime_rules_parser_get_value(doc, "status");
    sigma.detection = arkime_rules_parser_get(doc, "detection");

    if (!title)
        arkime_sigma_fail(&sigma, "it has no title");
    else if (arkime_rules_parser_get(doc, "correlation") || arkime_rules_parser_get(doc, "filter"))
        arkime_sigma_fail(&sigma, "correlation and filter rules aren't supported");
    else if (arkime_rules_parser_get(doc, "action"))
        arkime_sigma_fail(&sigma, "rule collections aren't supported");
    else if (status && (strcmp(status, "deprecated") == 0 || strcmp(status, "unsupported") == 0))
        arkime_sigma_fail(&sigma, "it is %s", status);
    else if (!sigma.detection || !sigma.detection->values)
        arkime_sigma_fail(&sigma, "it has no detection");

    if (sigma.error) {
        *error = sigma.error;
        return NULL;
    }

    GString *expression = g_string_new(NULL);
    sigma.selections = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, g_free);

    if (arkime_sigma_logsource(&sigma, doc)) {
        const YamlNode_t *condition = arkime_rules_parser_get(sigma.detection, "condition");
        if (!condition) {
            arkime_sigma_fail(&sigma, "it has no condition");
        } else if (strcmp(sigma.logsource, "zeek:x509") == 0) {
            // Zeek logs each cert by itself, so a rule matches one side's certs or the other's
            g_string_append(expression, "(cert.hash == EXISTS! && (");
            arkime_sigma_conditions(&sigma, condition, expression);
            g_hash_table_remove_all(sigma.selections);
            sigma.clientCert = TRUE;
            g_string_append(expression, ")) || (clientcert.hash == EXISTS! && (");
            arkime_sigma_conditions(&sigma, condition, expression);
            g_string_append(expression, "))");
        } else {
            arkime_sigma_conditions(&sigma, condition, expression);
        }
    }
    g_hash_table_destroy(sigma.selections);

    for (guint i = 0; !sigma.error && i < G_N_ELEMENTS(sigmaProtocols); i++) {
        if (strcmp(sigmaProtocols[i][0], sigma.logsource) == 0) {
            char *prefix = g_strdup_printf("%s && (", sigmaProtocols[i][1]);
            g_string_prepend(expression, prefix);
            g_string_append_c(expression, ')');
            g_free(prefix);
            break;
        }
    }

    if (!sigma.error) {
        // Fully compiled, a rule too large or complex to compile is skipped like one that can't convert
        char *perror = NULL;
        if (!arkime_rulesv2_compiles(ARKIME_RULE_TYPE_BEFORE_SAVE, expression->str, &perror)) {
            arkime_sigma_fail(&sigma, "its expression '%s' doesn't compile: %s", expression->str, perror);
            g_free(perror);
        }
    }

    if (sigma.error) {
        g_string_free(expression, TRUE);
        *error = sigma.error;
        return NULL;
    }

    if (config.debug)
        LOG("%s: Sigma rule '%s' is %s", filename, title, expression->str);

    YamlNode_t *rule = arkime_sigma_node(NULL, "sigma", NULL);
    char *name = arkime_sigma_clean(title, 200);
    arkime_sigma_node(rule, "name", g_strdup(name));
    // Both, each save only has the fields seen since the last one. A session's matches are one detection
    arkime_sigma_node(rule, "when", g_strdup("beforeBothSave"));
    arkime_sigma_node(rule, "expression", g_string_free(expression, FALSE));

    YamlNode_t *detect = arkime_sigma_node(rule, "detect", NULL);

    const char *sid = arkime_rules_parser_get_value(doc, "id");
    char *id = g_strdup_printf("sigma.%s", sid ? sid : title);
    for (char *c = id; *c; c++) {
        if (!g_ascii_isalnum(*c) && !strchr("._-:", *c))
            *c = '-';
    }
    arkime_sigma_node(detect, "id", id);
    arkime_sigma_node(detect, "name", name);

    const char *level = arkime_rules_parser_get_value(doc, "level");
    const char *severity = "medium";
    if (level && (strcmp(level, "critical") == 0 || strcmp(level, "high") == 0))
        severity = "high";
    else if (level && strcmp(level, "low") == 0)
        severity = "low";
    else if (level && strcmp(level, "informational") == 0)
        severity = "info";
    arkime_sigma_node(detect, "severity", g_strdup(severity));

    char *mitre = arkime_sigma_tags(doc, "attack.t", "T");
    if (mitre)
        arkime_sigma_node(detect, "mitre", mitre);
    char *cve = arkime_sigma_tags(doc, "cve.", "CVE-");
    if (cve)
        arkime_sigma_node(detect, "cve", cve);

    const GPtrArray *references = arkime_rules_parser_get_values(doc, "references");
    for (guint i = 0; references && i < references->len; i++) {
        const YamlNode_t *ref = g_ptr_array_index(references, i);
        if (ref->value == YAML_NODE_SEQUENCE_VALUE && !strchr(ref->key, ';') && strlen(ref->key) < 500) {
            arkime_sigma_node(detect, "reference", g_strdup(ref->key));
            break;
        }
    }

    const char *description = arkime_rules_parser_get_value(doc, "description");
    char *message = arkime_sigma_clean(description ? description : title, 1000);
    // The Detection Rule License wants the author kept in messages about a match
    const char *author = arkime_rules_parser_get_value(doc, "author");
    if (author) {
        char *cleanAuthor = arkime_sigma_clean(author, 300);
        if (*cleanAuthor) {
            char *withAuthor = g_strdup_printf("%s (author: %s)", message, cleanAuthor);
            g_free(message);
            message = withAuthor;
        }
        g_free(cleanAuthor);
    }
    arkime_sigma_node(detect, "message", message);

    // For tuning to match on
    if (level)
        arkime_sigma_node(rule, "sigma-level", g_strdup(level));
    arkime_sigma_node(rule, "sigma-status", g_strdup(status ? status : ""));
    const GPtrArray *tags = arkime_rules_parser_get_values(doc, "tags");
    GString *tagList = g_string_new(NULL);
    for (guint i = 0; tags && i < tags->len; i++) {
        const YamlNode_t *tag = g_ptr_array_index(tags, i);
        if (tag->value == YAML_NODE_SEQUENCE_VALUE && !strchr(tag->key, ','))
            g_string_append_printf(tagList, "%s%s", tagList->len ? "," : "", tag->key);
    }
    arkime_sigma_node(rule, "sigma-tags", g_string_free(tagList, FALSE));

    return rule;
}
/******************************************************************************/
LOCAL gboolean arkime_rules_is_sigma(const char *filename)
{
    return g_str_has_suffix(filename, ".sigma.yml") || g_str_has_suffix(filename, ".sigma.yaml");
}
/******************************************************************************/
/* Detection tuning, detectionsTuning files with disable, enable, modify and except lists that
 * change rules without editing the rulesets they came from. Each entry's keys must all
 * match, a key given more than once matches any of its values. Disable then enable then
 * modify, so enable wins over disable and later modify entries win over earlier ones.
 * An except entry's rules aren't raised on sessions its expression matches. */
typedef struct {
    char         *key;
    GPatternSpec *glob;  // lowercased, matched against the lowercased value
    GRegex       *re;
} ArkimeTuneMatch_t;

typedef struct {
    GPtrArray *matches;  // sorted by key
    char      *set;      // modify's spec changes
    char      *expression;       // except's
    ArkimeRulesV2Prog_t *prog;   // expression compiled, swapped when a shortcut changes
    char      *where;    // file and entry, for warnings
    uint32_t   hits;
} ArkimeTuneEntry_t;

#define ARKIME_TUNE_DISABLE 0
#define ARKIME_TUNE_ENABLE  1
#define ARKIME_TUNE_MODIFY  2
#define ARKIME_TUNE_EXCEPT  3
#define ARKIME_TUNE_NUM     4
LOCAL const char *tuneLists[ARKIME_TUNE_NUM] = {"disable", "enable", "modify", "except"};

typedef struct {
    GPtrArray *lists[ARKIME_TUNE_NUM];
} ArkimeTuning_t;

LOCAL const char *tuneKeys[] = {"id", "ruleset", "file", "name", "category", "severity", "sigma-level", "sigma-status", "sigma-tags", NULL};
LOCAL const char *tuneSetKeys[] = {"severity", "suppress", "category", "scope", "name", "session", "tag", NULL};

LOCAL char          **tuningFiles;      // as configured
LOCAL char          **tuningPaths;      // dir/base of each, what the monitor reports
LOCAL ArkimeTuning_t *tuningCurrent;    // owned by detections.c once used
LOCAL char           *tuningSnapshot;   // the tuning files' stats when last loaded
LOCAL gboolean        tuningReport;
LOCAL gboolean        rulesStarted;     // after startup a bad tuning file or a vanished rules file is logged, not fatal
/******************************************************************************/
LOCAL void arkime_rules_tune_match_free(gpointer data)
{
    ArkimeTuneMatch_t *m = data;
    g_free(m->key);
    if (m->glob)
        g_pattern_spec_free(m->glob);
    if (m->re)
        g_regex_unref(m->re);
    ARKIME_TYPE_FREE(ArkimeTuneMatch_t, m);
}
/******************************************************************************/
LOCAL void arkime_rules_tune_entry_free(gpointer data)
{
    ArkimeTuneEntry_t *e = data;
    g_ptr_array_free(e->matches, TRUE);
    g_free(e->set);
    g_free(e->expression);
    if (e->prog)
        arkime_rulesv2_prog_free(e->prog);
    g_free(e->where);
    ARKIME_TYPE_FREE(ArkimeTuneEntry_t, e);
}
/******************************************************************************/
LOCAL void arkime_rules_tuning_free(gpointer data)
{
    ArkimeTuning_t *t = data;
    for (int l = 0; l < ARKIME_TUNE_NUM; l++)
        g_ptr_array_free(t->lists[l], TRUE);
    ARKIME_TYPE_FREE(ArkimeTuning_t, t);
}
/******************************************************************************/
LOCAL gint arkime_rules_tune_match_cmp(gconstpointer a, gconstpointer b)
{
    return strcmp((*(ArkimeTuneMatch_t **)a)->key, (*(ArkimeTuneMatch_t **)b)->key);
}
/******************************************************************************/
// The last value of key in a spec, like arkime_detection_rule_build reads it
LOCAL char *arkime_rules_spec_value(const char *spec, const char *key)
{
    char  *value = NULL;
    char **parts = g_strsplit(spec, ";", 0);
    for (int i = 0; parts[i]; i++) {
        char *colon = strchr(parts[i], ':');
        if (!colon)
            continue;
        *colon = 0;
        if (strcmp(g_strstrip(parts[i]), key) == 0) {
            g_free(value);
            value = g_strdup(g_strstrip(colon + 1));
        }
    }
    g_strfreev(parts);
    return value;
}
/******************************************************************************/
LOCAL gboolean arkime_rules_tune_value_match(const ArkimeTuneMatch_t *m, const char *value)
{
    if (!value)
        value = "";
    if (m->re)
        return g_regex_match(m->re, value, 0, NULL);
    char *lower = g_ascii_strdown(value, -1);
#if GLIB_CHECK_VERSION(2, 70, 0)
    const gboolean match = g_pattern_spec_match_string(m->glob, lower);
#else
    const gboolean match = g_pattern_match_string(m->glob, lower);
#endif
    g_free(lower);
    return match;
}
/******************************************************************************/
// The rule's values for each tuning key, in tuneKeys order
typedef struct {
    const char *values[9];
    char       *own[4];
} ArkimeTuneRule_t;

LOCAL void arkime_rules_tune_rule(ArkimeTuneRule_t *tr, const char *id, const char *spec, const ArkimeDetectionSource_t *src)
{
    static const char *severities[] = {"", "high", "medium", "low", "info"};

    tr->values[0] = id;

    tr->own[0] = arkime_rules_spec_value(spec, "ruleset");
    if (!tr->own[0]) {
        const char *dot = strchr(id, '.');
        tr->own[0] = dot ? g_strndup(id, dot - id) : g_strdup(id);
    }
    tr->values[1] = tr->own[0];
    tr->values[2] = src ? src->file : NULL;
    tr->own[1] = arkime_rules_spec_value(spec, "name");
    tr->values[3] = tr->own[1] && *tr->own[1] ? tr->own[1] : id;
    tr->own[2] = arkime_rules_spec_value(spec, "category");
    tr->values[4] = tr->own[2];

    // The same names and default as arkime_detection_rule_build
    tr->own[3] = arkime_rules_spec_value(spec, "severity");
    int sev = 3;
    if (tr->own[3]) {
        if (g_ascii_isdigit(tr->own[3][0]))
            sev = atoi(tr->own[3]);
        else if (g_ascii_strcasecmp(tr->own[3], "critical") == 0)
            sev = 1;
        for (int i = 1; i <= 4; i++) {
            if (g_ascii_strcasecmp(tr->own[3], severities[i]) == 0)
                sev = i;
        }
    }
    tr->values[5] = sev >= 1 && sev <= 4 ? severities[sev] : "";
    tr->values[6] = src ? src->sigmaLevel : NULL;
    tr->values[7] = src ? src->sigmaStatus : NULL;
    tr->values[8] = src ? src->sigmaTags : NULL;
}
/******************************************************************************/
LOCAL gboolean arkime_rules_tune_entry_match(ArkimeTuneEntry_t *e, const ArkimeTuneRule_t *tr)
{
    guint i = 0;
    while (i < e->matches->len) {
        const char *key = ((ArkimeTuneMatch_t *)g_ptr_array_index(e->matches, i))->key;
        int k = 0;
        while (strcmp(tuneKeys[k], key) != 0)
            k++;

        gboolean any = FALSE;
        for (; i < e->matches->len; i++) {
            const ArkimeTuneMatch_t *m = g_ptr_array_index(e->matches, i);
            if (strcmp(m->key, key) != 0)
                break;
            if (any)
                continue;
            if (strcmp(key, "sigma-tags") == 0) {
                char **tags = g_strsplit(tr->values[k] ? tr->values[k] : "", ",", 0);
                for (int t = 0; tags[t] && !any; t++)
                    any = arkime_rules_tune_value_match(m, tags[t]);
                g_strfreev(tags);
            } else {
                any = arkime_rules_tune_value_match(m, tr->values[k]);
            }
        }
        if (!any)
            return FALSE;
    }
    e->hits++;
    return TRUE;
}
/******************************************************************************/
// Called with detections.c's rules lock. The spec changes to make, NULL for none.
// excepts gets the except entries for the rule, NULL for none, the caller frees the array.
char *arkime_rules_tuning_apply(void *data, const char *id, const char *spec, const ArkimeDetectionSource_t *src, gboolean *disabled, gboolean *reenabled, GPtrArray **excepts)
{
    ArkimeTuning_t *t = data;
    ArkimeTuneRule_t tr;
    memset(&tr, 0, sizeof(tr));
    arkime_rules_tune_rule(&tr, id, spec, src);

    gboolean matched[2] = {FALSE, FALSE};
    for (int l = ARKIME_TUNE_DISABLE; l <= ARKIME_TUNE_ENABLE; l++) {
        // Every entry is checked so each one's hits are right for the warnings
        for (guint i = 0; i < t->lists[l]->len; i++)
            matched[l] |= arkime_rules_tune_entry_match(g_ptr_array_index(t->lists[l], i), &tr);
    }
    *disabled = matched[ARKIME_TUNE_DISABLE] && !matched[ARKIME_TUNE_ENABLE];
    *reenabled = matched[ARKIME_TUNE_DISABLE] && matched[ARKIME_TUNE_ENABLE];

    GString *set = NULL;
    for (guint i = 0; i < t->lists[ARKIME_TUNE_MODIFY]->len; i++) {
        ArkimeTuneEntry_t *e = g_ptr_array_index(t->lists[ARKIME_TUNE_MODIFY], i);
        if (!arkime_rules_tune_entry_match(e, &tr))
            continue;
        if (!set)
            set = g_string_new(e->set);
        else
            g_string_append_printf(set, ";%s", e->set);
    }

    for (guint i = 0; excepts && i < t->lists[ARKIME_TUNE_EXCEPT]->len; i++) {
        ArkimeTuneEntry_t *e = g_ptr_array_index(t->lists[ARKIME_TUNE_EXCEPT], i);
        if (!arkime_rules_tune_entry_match(e, &tr))
            continue;
        if (!*excepts)
            *excepts = g_ptr_array_new();
        g_ptr_array_add(*excepts, e);
    }

    for (int i = 0; i < 4; i++)
        g_free(tr.own[i]);
    return set ? g_string_free(set, FALSE) : NULL;
}
/******************************************************************************/
// Packet threads, the except entry whose expression matches the session, NULL for none
const char *arkime_rules_tuning_excepted(const GPtrArray *excepts, ArkimeSession_t *session)
{
    for (guint i = 0; i < excepts->len; i++) {
        const ArkimeTuneEntry_t *e = g_ptr_array_index(excepts, i);
        if (arkime_rulesv2_eval(ARKIME_THREAD_ATOMIC_LOAD(e->prog), session, NULL))
            return e->where;
    }
    return NULL;
}
/******************************************************************************/
// Main thread, compile the except entry again, which also marks the shortcuts it uses
LOCAL void arkime_rules_tune_compile(ArkimeTuneEntry_t *e)
{
    ArkimeRulesV2Prog_t *old = e->prog;
    ARKIME_THREAD_ATOMIC_STORE(e->prog, arkime_rulesv2_compile("detection tuning", e->where, ARKIME_RULE_TYPE_BEFORE_SAVE, e->expression));
    arkime_free_later(old, (GDestroyNotify)arkime_rulesv2_prog_free);
}
/******************************************************************************/
LOCAL void arkime_rules_tuning_compile()
{
    for (guint i = 0; tuningCurrent && i < tuningCurrent->lists[ARKIME_TUNE_EXCEPT]->len; i++)
        arkime_rules_tune_compile(g_ptr_array_index(tuningCurrent->lists[ARKIME_TUNE_EXCEPT], i));
}
/******************************************************************************/
#define TUNE_FAIL(...) do { LOG("ERROR - " __VA_ARGS__); return FALSE; } while (0)

LOCAL gboolean arkime_rules_tune_add_match(ArkimeTuneEntry_t *e, const char *where, const char *key, const char *value)
{
    ArkimeTuneMatch_t *m = ARKIME_TYPE_ALLOC0(ArkimeTuneMatch_t);
    m->key = g_strdup(key);
    g_ptr_array_add(e->matches, m);
    if (strncmp(value, "re:", 3) == 0) {
        GError *error = NULL;
        m->re = g_regex_new(value + 3, G_REGEX_CASELESS, 0, &error);
        if (!m->re) {
            LOG("ERROR - %s: %s regex '%s' %s", where, key, value + 3, arkime_gerror_message(error));
            g_error_free(error);
            return FALSE;
        }
    } else {
        char *lower = g_ascii_strdown(value, -1);
        m->glob = g_pattern_spec_new(lower);
        g_free(lower);
    }
    return TRUE;
}
/******************************************************************************/
LOCAL gboolean arkime_rules_tune_add_entry(ArkimeTuning_t *t, const char *filename, int list, guint n, YamlNode_t *node)
{
    ArkimeTuneEntry_t *e = ARKIME_TYPE_ALLOC0(ArkimeTuneEntry_t);
    e->matches = g_ptr_array_new_with_free_func(arkime_rules_tune_match_free);
    e->where = g_strdup_printf("%s %s entry %u", filename, tuneLists[list], n + 1);
    g_ptr_array_add(t->lists[list], e);

    if (!node->values || node->value)
        TUNE_FAIL("%s isn't a list of keys like id: and ruleset:", e->where);

    for (guint i = 0; i < node->values->len; i++) {
        YamlNode_t *kv = g_ptr_array_index(node->values, i);
        if (strcmp(kv->key, "set") == 0) {
            if (list != ARKIME_TUNE_MODIFY)
                TUNE_FAIL("%s has set:, which only modify entries can have", e->where);
            if (!kv->values || kv->value)
                TUNE_FAIL("%s set: isn't a list of options like severity: low", e->where);
            GString *set = g_string_new(NULL);
            for (guint s = 0; s < kv->values->len; s++) {
                const YamlNode_t *opt = g_ptr_array_index(kv->values, s);
                if (!g_strv_contains(tuneSetKeys, opt->key)) {
                    g_string_free(set, TRUE);
                    TUNE_FAIL("%s set: can't change %s, only severity, suppress, category, scope, name, session and tag", e->where, opt->key);
                }
                if (!opt->value || opt->value == YAML_NODE_SEQUENCE_VALUE || strchr(opt->value, ';')) {
                    g_string_free(set, TRUE);
                    TUNE_FAIL("%s set: %s must be one value without a ;", e->where, opt->key);
                }
                g_string_append_printf(set, "%s%s:%s", set->len ? ";" : "", opt->key, opt->value);
            }
            e->set = g_string_free(set, FALSE);
            if (!*e->set || !arkime_detection_spec_ok(e->where, e->set))
                TUNE_FAIL("%s set: has nothing to change or a bad value", e->where);
            continue;
        }

        if (strcmp(kv->key, "expression") == 0) {
            if (list != ARKIME_TUNE_EXCEPT)
                TUNE_FAIL("%s has expression:, which only except entries can have", e->where);
            if (!kv->value || kv->value == YAML_NODE_SEQUENCE_VALUE || e->expression)
                TUNE_FAIL("%s expression: must be one expression", e->where);
            char *error = NULL;
            if (!arkime_rulesv2_compiles(ARKIME_RULE_TYPE_BEFORE_SAVE, kv->value, &error)) {
                LOG("ERROR - %s expression error: %s", e->where, error);
                g_free(error);
                return FALSE;
            }
            e->expression = g_strdup(kv->value);
            arkime_rules_tune_compile(e);
            continue;
        }

        if (!g_strv_contains(tuneKeys, kv->key))
            TUNE_FAIL("%s has unknown key %s, use id, ruleset, file, name, category, severity, sigma-level, sigma-status or sigma-tags", e->where, kv->key);

        if (kv->value == YAML_NODE_SEQUENCE_VALUE || (!kv->value && !kv->values))
            TUNE_FAIL("%s %s has no value", e->where, kv->key);
        if (kv->value) {
            if (!arkime_rules_tune_add_match(e, e->where, kv->key, kv->value))
                return FALSE;
            continue;
        }
        // A list of values, any of them matches
        for (guint v = 0; v < kv->values->len; v++) {
            const YamlNode_t *item = g_ptr_array_index(kv->values, v);
            if (item->value != YAML_NODE_SEQUENCE_VALUE)
                TUNE_FAIL("%s %s list can only have values", e->where, kv->key);
            if (!arkime_rules_tune_add_match(e, e->where, kv->key, item->key))
                return FALSE;
        }
    }

    if (e->matches->len == 0)
        TUNE_FAIL("%s needs at least one of id, ruleset, file, name, category, severity, sigma-level, sigma-status or sigma-tags", e->where);
    if (list == ARKIME_TUNE_MODIFY && !e->set)
        TUNE_FAIL("%s needs a set: with what to change", e->where);
    if (list == ARKIME_TUNE_EXCEPT && !e->expression)
        TUNE_FAIL("%s needs an expression: for the sessions to leave out", e->where);
    g_ptr_array_sort(e->matches, arkime_rules_tune_match_cmp);
    return TRUE;
}
/******************************************************************************/
LOCAL gboolean arkime_rules_tune_read_file(ArkimeTuning_t *t, const char *filename)
{
    FILE *input = fopen(filename, "rb");
    if (!input)
        TUNE_FAIL("Couldn't open detection tuning file %s: %s", filename, strerror(errno));

    yaml_parser_t parser;
    yaml_parser_initialize(&parser);
    yaml_parser_set_input_file(&parser, input);
    yamlSoft = TRUE;
    YamlNode_t *doc = arkime_rules_parser_parse_yaml((char *)filename, NULL, &parser, FALSE, FALSE);
    yamlSoft = FALSE;
    const gboolean parseError = parser.error != YAML_NO_ERROR;
    yaml_parser_delete(&parser);
    fclose(input);

    if (parseError) {
        if (doc)
            arkime_rules_parser_free_node(doc);
        return FALSE;
    }
    // Empty, nothing to tune
    if (!doc)
        return TRUE;

    gboolean ok = TRUE;
    for (guint i = 0; ok && doc->values && i < doc->values->len; i++) {
        YamlNode_t *section = g_ptr_array_index(doc->values, i);
        int list = -1;
        for (int l = 0; l < ARKIME_TUNE_NUM; l++) {
            if (strcmp(section->key, tuneLists[l]) == 0)
                list = l;
        }
        if (list == -1) {
            LOG("ERROR - %s: unknown section %s, use disable, enable, modify and except", filename, section->key);
            ok = FALSE;
            break;
        }
        // Nothing under it, or every entry commented out
        if (section->value && !*section->value)
            continue;
        if (!section->values || section->value) {
            LOG("ERROR - %s: %s must be a list", filename, section->key);
            ok = FALSE;
            break;
        }
        for (guint n = 0; ok && n < section->values->len; n++)
            ok = arkime_rules_tune_add_entry(t, filename, list, n, g_ptr_array_index(section->values, n));
    }
    arkime_rules_parser_free_node(doc);
    return ok;
}
/******************************************************************************/
// How the tuning changed the rules, and which entries match nothing, once after each tuning load
LOCAL void arkime_rules_tuning_report()
{
    if (!tuningReport)
        return;
    tuningReport = FALSE;
    if (!tuningCurrent)
        return;

    int disabled, reenabled, modified, excepted;
    arkime_detection_tuning_counts(&disabled, &reenabled, &modified, &excepted);
    LOG("Detection tuning: %d rules disabled, %d enabled again, %d modified, %d with exceptions", disabled, reenabled, modified, excepted);

    // Suricata's rules are defined when their first alert arrives, so those can't be checked yet
    for (int l = 0; l < ARKIME_TUNE_NUM; l++) {
        for (guint i = 0; i < tuningCurrent->lists[l]->len; i++) {
            const ArkimeTuneEntry_t *e = g_ptr_array_index(tuningCurrent->lists[l], i);
            if (!e->hits)
                LOG("WARNING - %s doesn't match any rule yet", e->where);
        }
    }
}
/******************************************************************************/
LOCAL void arkime_rules_load(char **names, gpointer uw);

/* The monitor's files are every file in the tuning files' dirs with one of their names, and
 * it calls back for any change in those dirs, so only go on when a tuning file changed */
LOCAL void arkime_rules_tuning_load(char **names, gpointer UNUSED(uw))
{
    GString *snapshot = g_string_new(NULL);
    for (int f = 0; tuningPaths[f]; f++) {
        struct stat sb;
        if (stat(tuningPaths[f], &sb) == 0)
            g_string_append_printf(snapshot, "%lld %lld.%09ld %llu;", (long long)sb.st_size, (long long)ARKIME_STAT_MTIME(sb).tv_sec,
                                   (long)ARKIME_STAT_MTIME(sb).tv_nsec, (unsigned long long)sb.st_ino);
        else
            g_string_append(snapshot, "-;");
    }
    if (tuningSnapshot && strcmp(snapshot->str, tuningSnapshot) == 0) {
        g_string_free(snapshot, TRUE);
        return;
    }
    g_free(tuningSnapshot);
    tuningSnapshot = g_string_free(snapshot, FALSE);

    ArkimeTuning_t *t = ARKIME_TYPE_ALLOC0(ArkimeTuning_t);
    for (int l = 0; l < ARKIME_TUNE_NUM; l++)
        t->lists[l] = g_ptr_array_new_with_free_func(arkime_rules_tune_entry_free);

    int files = 0;
    for (int f = 0; tuningPaths[f]; f++) {
        if (!g_strv_contains((const char *const *)names, tuningPaths[f]))
            continue;
        files++;
        if (!arkime_rules_tune_read_file(t, tuningPaths[f])) {
            arkime_rules_tuning_free(t);
            if (!rulesStarted)
                CONFIGEXIT("Fix the detection tuning file %s", tuningFiles[f]);
            LOG("ERROR - Keeping the detection tuning from before, fix %s", tuningFiles[f]);
            return;
        }
    }

    if (files == 0) {
        arkime_rules_tuning_free(t);
        t = NULL;
    }
    if (!t && !tuningCurrent)
        return;
    if (rulesStarted)
        LOG("Reloading the detection tuning");
    tuningCurrent = t;
    tuningReport = TRUE;
    arkime_detection_tuning_use(t, t ? arkime_rules_tuning_free : NULL);

    // Rules that only raise a detection the tuning turns on or off are compiled or skipped
    arkime_detections_dir_reload();
    if (rulesLoaded)
        arkime_rules_load(rulesLoaded, NULL);
    else if (rulesStarted)
        arkime_rules_tuning_report();
}
/******************************************************************************/
// detectionsTuning, missing files are fine so a container can mount one later
LOCAL void arkime_rules_tuning_init()
{
    char **configured = arkime_config_str_list(NULL, "detectionsTuning", NULL);
    const gboolean explicit = configured != NULL;
    tuningFiles = configured ? configured : g_strsplit(CONFIG_PREFIX "/etc/detections.tuning.yml", ";", 0);

    GPtrArray *paths = g_ptr_array_new();
    GPtrArray *dirs = g_ptr_array_new_with_free_func(g_free);
    GString   *bases = g_string_new(NULL);
    for (int f = 0; tuningFiles[f]; f++) {
        if (!*tuningFiles[f])
            continue;
        char *dir = g_path_get_dirname(tuningFiles[f]);
        char *base = g_path_get_basename(tuningFiles[f]);
        g_ptr_array_add(paths, g_build_filename(dir, base, NULL));
        if (explicit && !g_file_test(dir, G_FILE_TEST_IS_DIR))
            LOG("WARNING - Detection tuning file %s's directory doesn't exist, restart capture once it does", tuningFiles[f]);
        else if (explicit && !g_file_test(tuningFiles[f], G_FILE_TEST_EXISTS))
            LOG("Detection tuning file %s doesn't exist yet, it is loaded once it does", tuningFiles[f]);
        g_string_append_printf(bases, "%s%s", bases->len ? ";" : "", base);
        g_free(base);

        gboolean seen = FALSE;
        for (guint d = 0; d < dirs->len; d++)
            seen |= strcmp(g_ptr_array_index(dirs, d), dir) == 0;
        if (!seen && g_file_test(dir, G_FILE_TEST_IS_DIR))
            g_ptr_array_add(dirs, dir);
        else
            g_free(dir);
    }
    g_ptr_array_add(paths, NULL);
    tuningPaths = (char **)g_ptr_array_free(paths, FALSE);

    if (dirs->len > 0) {
        g_ptr_array_add(dirs, NULL);
        arkime_config_monitor_dir_files("detection tuning files", (char **)dirs->pdata, bases->str, arkime_rules_tuning_load, NULL);
    }
    g_ptr_array_free(dirs, TRUE);
    g_string_free(bases, TRUE);
}
LOCAL void arkime_rules_load(char **names, gpointer UNUSED(uw))
{
    ArkimeRulesInfo_t *freeing = current;

    if (names != rulesLoaded) {
        char **old = rulesLoaded;
        rulesLoaded = g_strdupv(names);
        g_strfreev(old);
    }
    arkime_nets_rules_unuse();
    arkime_rulesv2_share_start();
    arkime_rules_tuning_compile();

    for (int t = 0; t < ARKIME_RULE_TYPE_NUM; t++) {
        if (!loading.rules[t])
            loading.rules[t] = g_ptr_array_new();
    }

    loadDetectFiles = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, g_free);
    loadDetectDefs = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, (GDestroyNotify)g_ptr_array_unref);

    // Read all the rule files, later files override earlier ones by rule name
    GPtrArray *parents = g_ptr_array_new();
    GPtrArray *pending = g_ptr_array_new();
    int sigmaLoaded = 0, sigmaSkipped = 0;
    for (int i = 0; names[i]; i++) {
        // TODO, remove in 7.1
        // featherprint.rules.yaml was the viewer's override file before featherprint was released
        const char *base = strrchr(names[i], '/');
        if (strcmp(base ? base + 1 : names[i], "featherprint.rules.yaml") == 0) {
            LOG("WARNING - Skipping %s, it isn't used anymore and should be deleted", names[i]);
            continue;
        }
        if (arkime_detections_dir_skip(names[i])) {
            if (config.debug)
                LOG("Skipping %s since disabled or overridden", names[i]);
            continue;
        }

        yaml_parser_t parser;
        yaml_parser_initialize(&parser);
        FILE *input = fopen(names[i], "rb");
        if (!input) {
            // A tuning reload uses the last list, a file can be gone before the rules monitor notices
            if (!rulesStarted)
                CONFIGEXIT("cannot open rules file %s", names[i]);
            LOG("WARNING - Skipping rules file %s, it can't be opened: %s", names[i], strerror(errno));
            yaml_parser_delete(&parser);
            continue;
        }

        yaml_parser_set_input_file(&parser, input);

        if (arkime_rules_is_sigma(names[i])) {
            YamlNode_t *doc;
            while ((doc = arkime_rules_parser_parse_yaml(names[i], NULL, &parser, FALSE, FALSE))) {
                g_ptr_array_add(parents, doc);
                char *error = NULL;
                YamlNode_t *rule = arkime_sigma_convert(names[i], doc, &error);
                if (!rule) {
                    sigmaSkipped++;
                    if (config.debug) {
                        const char *title = arkime_rules_parser_get_value(doc, "title");
                        LOG("%s: Skipping Sigma rule '%s', %s", names[i], title ? title : "", error);
                    }
                    g_free(error);
                    continue;
                }
                sigmaLoaded++;
                g_ptr_array_add(parents, rule);
                arkime_rules_pending_add(names[i], rule, arkime_rules_parser_get_value(rule, "name"), FALSE, pending);
            }
            yaml_parser_delete(&parser);
            fclose(input);
            continue;
        }

        YamlNode_t *parent = arkime_rules_parser_parse_yaml(names[i], NULL, &parser, FALSE, TRUE);
        yaml_parser_delete(&parser);
        fclose(input);
        if (!parent) {
            LOG("WARNING - %s has no rules", names[i]);
            continue;
        }
        if (config.debug > 1) {
            arkime_rules_parser_print(parent, 0);
        }
        g_ptr_array_add(parents, parent);
        arkime_rules_parser_load_file(names[i], parent, pending);
    }

    if (sigmaSkipped)
        LOG("Loaded %d Sigma rules, skipped %d%s", sigmaLoaded, sigmaSkipped, config.debug ? "" : ", run with --debug to see why");

    // Now load the rules that survived, after gathering the definitions of each detection
    for (guint p = 0; p < pending->len; p++) {
        const ArkimeRulePending_t *rp = g_ptr_array_index(pending, p);
        arkime_rules_parser_load_rule(rp->filename, rp->node, TRUE);
    }
    for (guint p = 0; p < pending->len; p++) {
        ArkimeRulePending_t *rp = g_ptr_array_index(pending, p);
        arkime_rules_parser_load_rule(rp->filename, rp->node, FALSE);
        ARKIME_TYPE_FREE(ArkimeRulePending_t, rp);
    }
    g_ptr_array_free(pending, TRUE);
    g_hash_table_destroy(loadDetectFiles);
    loadDetectFiles = NULL;
    g_hash_table_destroy(loadDetectDefs);
    loadDetectDefs = NULL;
    arkime_rulesv2_share_end();

    for (guint p = 0; p < parents->len; p++)
        arkime_rules_parser_free_node(g_ptr_array_index(parents, p));
    g_ptr_array_free(parents, TRUE);

    // Part 2, which will also copy loading to current
    arkime_rules_load_complete();

    if (freeing)
        arkime_free_later(freeing, (GDestroyNotify) arkime_rules_free);

    arkime_rules_tuning_report();
}
/******************************************************************************/
// Main thread, a shortcut the rules or the tuning use changed
void arkime_rules_reload()
{
    if (!rulesLoaded) {
        arkime_nets_rules_unuse();
        arkime_rules_tuning_compile();
        return;
    }
    LOG("Reloading the rules files, a shortcut they use changed");
    arkime_rules_load(rulesLoaded, NULL);
}
/******************************************************************************/
/* Precompile a filter for every DLT Arkime supports, indexed by the supported-DLT
 * index, so packets pick theirs at match time and no per-file recompile is
 * needed. Packet threads may be reading bpfp[] so never mutate a live program,
 * build fresh ones, atomically swap each pointer, and let arkime_free_later
 * release the old ones after readers have quiesced. */
void arkime_rules_bpf_compile(const char *filename, const char *bpf, struct bpf_program **bpfp)
{
    const int snaplen = config.snapLen > 0 ? config.snapLen : ARKIME_PACKET_MAX_LEN;
    const int dltCount = arkime_packet_dlt_index_count();

    int compiled = 0;
    int attempted = 0;
    for (int d = 0; d < dltCount; d++) {
        const int dlt = arkime_packet_index_to_dlt(d);

        // BPF doesn't apply to NFLOG, leave an empty program so the
        // rule simply never matches NFLOG packets.
        struct bpf_program *newbpfp = g_new0(struct bpf_program, 1);
        if (dlt != DLT_NFLOG) {
            attempted++;
            pcap_t *deadPcap = pcap_open_dead(dlt, snaplen);
            if (pcap_compile(deadPcap, newbpfp, bpf, 1, PCAP_NETMASK_UNKNOWN) == -1) {
                // The filter may be valid for some DLTs but not others
                // (e.g. "ether ..." on DLT_RAW); only treat it as fatal
                // below if it fails to compile for every DLT.
                newbpfp->bf_len = 0;
                newbpfp->bf_insns = NULL;
            } else {
                compiled++;
            }
            pcap_close(deadPcap);
        }

        struct bpf_program *oldbpfp = bpfp[d];
        ARKIME_THREAD_ATOMIC_STORE(bpfp[d], newbpfp);
        if (oldbpfp)
            arkime_free_later(oldbpfp, arkime_rules_bpfp_free);
    }

    if (attempted > 0 && compiled == 0 && !config.ignoreErrors) {
        pcap_t *deadPcap = pcap_open_dead(DLT_EN10MB, snaplen);
        CONFIGEXIT("Couldn't compile bpf filter %s: '%s' with %s", filename, bpf, pcap_geterr(deadPcap));
    }
}
/******************************************************************************/
/* Called on the main thread once rules are (re)loaded. */
void arkime_rules_recompile()
{
    for (int t = 0; t < ARKIME_RULE_TYPE_NUM; t++) {
        if (!current->rules[t])
            continue;
        for (guint r = 0; r < current->rules[t]->len; r++) {
            ArkimeRule_t *rule = g_ptr_array_index(current->rules[t], r);
            if (rule->bpf)
                arkime_rules_bpf_compile(rule->filename, rule->bpf, rule->bpfp);
            if (rule->prog)
                arkime_rulesv2_recompile(rule->prog, rule->filename);
        }
    }
}
/******************************************************************************/
// For fieldSet, triggerField was just set to triggerValue, else -1
LOCAL void arkime_rules_match(ArkimeSession_t *const session, ArkimeRule_t *const rule, ArkimePacket_t *packet, int triggerField, const void *triggerValue)
{
    if (rule->log) {
        char ipStr[200];

        arkime_session_pretty_string(session, ipStr, sizeof(ipStr));

        if (rule->prog) {
            GString *explain = g_string_new(NULL);
            arkime_rulesv2_explain(rule->prog, session, packet, triggerField, triggerValue, explain);
#ifndef FUZZLOCH // still build the explain so it gets fuzzed, just don't spam the log
            if (explain->len > 0)
                LOG("%s - %s - %s", rule->name, ipStr, explain->str);
#endif
            g_string_free(explain, TRUE);
        }
    }
    ARKIME_THREAD_INCR(rule->matched);
    arkime_field_ops_run(session, &rule->ops);
    if (rule->detection)
        arkime_detection_add(session, rule->detection - 1, rule->detectMessage, rule->detectMessage ? -1 : 0, NULL, NULL, 0);
}
/******************************************************************************/
// One field being set, and the rules already checked for it
typedef struct {
    const void   *value;
    ArkimeRule_t *rules[32];
    int           num;
    GHashTable   *more;     // once rules is full
    GHashTable   *only;     // just these rules, while finding deferred ones
    int           ngot;     // internal fields' getCb results, NULL is no values
    int16_t       gotPos[8];
    void         *gotValue[8];
} ArkimeRulesSetEvent_t;

// Whether every field the rule requires, other than the one being set, has a value
LOCAL gboolean arkime_rules_has_required(const ArkimeRule_t *rule, ArkimeSession_t *session, int setPos, ArkimeRulesSetEvent_t *event)
{
    const int16_t *required;
    const int num = arkime_rulesv2_required(rule->prog, &required);
    for (int r = 0; r < num; r++) {
        const int pos = required[r];
        if (pos == setPos)
            continue;
        if (pos < config.minInternalField) {
            if (pos >= session->maxFields || !session->fields[pos])
                return FALSE;
            continue;
        }
        int g;
        for (g = 0; g < event->ngot && event->gotPos[g] != pos; g++);
        void *value;
        if (g < event->ngot) {
            value = event->gotValue[g];
        } else {
            value = config.fields[pos]->getCb(session, pos);
            if (event->ngot < (int)G_N_ELEMENTS(event->gotPos)) {
                event->gotPos[event->ngot] = pos;
                event->gotValue[event->ngot++] = value;
            }
        }
        if (!value)
            return FALSE;
    }
    return TRUE;
}

// A rule can be indexed under several keys that match the same value, returns if it was already checked
LOCAL gboolean arkime_rules_set_event_seen(ArkimeRulesSetEvent_t *event, ArkimeRule_t *rule)
{
    for (int s = 0; s < event->num; s++) {
        if (event->rules[s] == rule)
            return TRUE;
    }
    if (event->num < (int)G_N_ELEMENTS(event->rules)) {
        event->rules[event->num++] = rule;
        return FALSE;
    }
    if (!event->more)
        event->more = g_hash_table_new(NULL, NULL);
    return !g_hash_table_add(event->more, rule);
}
/******************************************************************************/
LOCAL void arkime_rules_run_field_set_rules(ArkimeSession_t *session, int pos, GPtrArray *rules, ArkimeRulesSetEvent_t *event)
{
    for (int r = 0; r < (int)rules->len; r++) {
        ArkimeRule_t *rule = g_ptr_array_index(rules, r);
        if (event->only && !g_hash_table_contains(event->only, rule))
            continue;
        if (!arkime_rules_has_required(rule, session, pos, event) || arkime_rules_set_event_seen(event, rule))
            continue;

        if (arkime_rulesv2_eval_set(rule->prog, session, pos, event->value))
            arkime_rules_match(session, rule, NULL, pos, event->value);
    }
}
/******************************************************************************/
// Whether lit is in value at start
LOCAL gboolean arkime_rules_lit_at(const ArkimeRulesLit_t *lit, const uint8_t *value, int len, int start)
{
    const int klen = lit->key[1];
    if (start < 0 || start + klen > len)
        return FALSE;
    switch (lit->key[0] & ~ARKIME_RULES_STR_MATCH_NOCASE) {
    case ARKIME_RULES_STR_MATCH_HEAD:
        if (start != 0)
            return FALSE;
        break;
    case ARKIME_RULES_STR_MATCH_TAIL:
        if (start + klen != len)
            return FALSE;
        break;
    }
    const uint8_t *str = lit->key + 2;
    if (!(lit->key[0] & ARKIME_RULES_STR_MATCH_NOCASE))
        return memcmp(value + start, str, klen) == 0;
    for (int i = 0; i < klen; i++) {
        if (ARKIME_RULES_LOWER(value[start + i]) != str[i])
            return FALSE;
    }
    return TRUE;
}
/******************************************************************************/
// Run the rules of every head, tail and contains string in value, once each
LOCAL void arkime_rules_lits_scan_one(ArkimeSession_t *session, int pos, const ArkimeRulesLits_t *lits, const char *value, ArkimeRulesSetEvent_t *event)
{
    const uint8_t *v = (const uint8_t *)value;
    const int len = strlen(value);
    const ArkimeRulesLit_t *done[16];
    int ndone = 0;

    for (guint s = 0; s < lits->shorts->len; s++) {
        const ArkimeRulesLit_t *lit = g_ptr_array_index(lits->shorts, s);
        const int klen = lit->key[1];
        const int type = lit->key[0] & ~ARKIME_RULES_STR_MATCH_NOCASE;
        int start = type == ARKIME_RULES_STR_MATCH_TAIL ? len - klen : 0;
        const int last = type == ARKIME_RULES_STR_MATCH_CONTAINS ? len - klen : start;
        for (; start <= last; start++) {
            if (arkime_rules_lit_at(lit, v, len, start)) {
                arkime_rules_run_field_set_rules(session, pos, lit->rules, event);
                break;
            }
        }
    }

    uint32_t gram = 0;
    for (int i = 0; i < len; i++) {
        gram = gram << 8 | ARKIME_RULES_LOWER(v[i]);
        if (i < 3)
            continue;
        const uint32_t bit = ARKIME_RULES_GRAM_BIT(gram);
        if (!(lits->filter[bit >> 6] & (1ULL << (bit & 63))))
            continue;
        const GPtrArray *same = g_hash_table_lookup(lits->grams, GUINT_TO_POINTER(gram));
        if (!same)
            continue;
        for (guint s = 0; s < same->len; s++) {
            const ArkimeRulesLit_t *lit = g_ptr_array_index(same, s);
            if (!arkime_rules_lit_at(lit, v, len, i - 3 - lit->off))
                continue;
            gboolean seen = FALSE;
            for (int d = 0; d < ndone && !seen; d++)
                seen = done[d] == lit;
            if (seen)
                continue;
            if (ndone < (int)G_N_ELEMENTS(done))
                done[ndone++] = lit;
            arkime_rules_run_field_set_rules(session, pos, lit->rules, event);
        }
    }
}
/******************************************************************************/
/* A caseless regex's k and s also match the kelvin sign and the long s, the
 * only non ascii letters that fold to ascii ones, so scan with them folded too */
LOCAL void arkime_rules_lits_scan(ArkimeSession_t *session, int pos, const ArkimeRulesLits_t *lits, const char *value, ArkimeRulesSetEvent_t *event)
{
    arkime_rules_lits_scan_one(session, pos, lits, value, event);
    if (!strstr(value, "\xE2\x84\xAA") && !strstr(value, "\xC5\xBF"))
        return;

    GString *folded = g_string_new(NULL);
    for (const char *v = value; *v;) {
        if (strncmp(v, "\xE2\x84\xAA", 3) == 0) {
            g_string_append_c(folded, 'k');
            v += 3;
        } else if (strncmp(v, "\xC5\xBF", 2) == 0) {
            g_string_append_c(folded, 's');
            v += 2;
        } else {
            g_string_append_c(folded, *v++);
        }
    }
    arkime_rules_lits_scan_one(session, pos, lits, folded->str, event);
    g_string_free(folded, TRUE);
}
/******************************************************************************/
// Find deferred rules by every value of one string field
LOCAL void arkime_rules_defer_values(ArkimeSession_t *session, int pos, const ArkimeRulesInfo_t *info, int f, ArkimeRulesSetEvent_t *event)
{
    const ArkimeFieldInfo_t *finfo = config.fields[f];
    const char *one = NULL;
    const GPtrArray *sarray = NULL;
    GHashTable *ghash = NULL;
    const ArkimeStringHashStd_t *shash = NULL;

    if (f >= config.minInternalField) {
        void *value = finfo->getCb(session, f);
        if (!value)
            return;
        switch (finfo->type) {
        case ARKIME_FIELD_TYPE_STR:
            one = value;
            break;
        case ARKIME_FIELD_TYPE_STR_ARRAY:
            sarray = value;
            break;
        case ARKIME_FIELD_TYPE_STR_GHASH:
            ghash = value;
            break;
        default:
            return;
        }
    } else {
        if (f >= session->maxFields || !session->fields[f])
            return;
        const ArkimeField_t *field = session->fields[f];
        switch (finfo->type) {
        case ARKIME_FIELD_TYPE_STR:
            one = field->str;
            break;
        case ARKIME_FIELD_TYPE_STR_ARRAY:
            sarray = field->sarray;
            break;
        case ARKIME_FIELD_TYPE_STR_HASH:
            shash = field->shash;
            break;
        case ARKIME_FIELD_TYPE_STR_GHASH:
            ghash = field->ghash;
            break;
        default:
            return;
        }
    }

#define DEFER_ONE(v) do { \
        const char *dv = (v); \
        if (info->fieldsHash[f]) { \
            GPtrArray *drules = g_hash_table_lookup(info->fieldsHash[f], dv); \
            if (drules) \
                arkime_rules_run_field_set_rules(session, pos, drules, event); \
        } \
        if (info->fieldsLits[f]) \
            arkime_rules_lits_scan(session, pos, info->fieldsLits[f], dv, event); \
    } while (0)

    if (one)
        DEFER_ONE(one);
    if (sarray) {
        for (guint i = 0; i < sarray->len; i++)
            DEFER_ONE(g_ptr_array_index(sarray, i));
    }
    if (shash) {
        const ArkimeString_t *hstring;
        HASH_FORALL2(s_, *shash, hstring) {
            DEFER_ONE(hstring->str);
        }
    }
    if (ghash) {
        GHashTableIter iter;
        gpointer ikey;
        g_hash_table_iter_init(&iter, ghash);
        while (g_hash_table_iter_next(&iter, &ikey, NULL))
            DEFER_ONE(ikey);
    }
#undef DEFER_ONE
}
/******************************************************************************/
LOCAL void arkime_rules_defer_run(ArkimeSession_t *session, int pos, const ArkimeRulesInfo_t *info, const ArkimeRulesDefer_t *defer, ArkimeRulesSetEvent_t *event)
{
    for (int side = 0; side < 2; side++) {
        const struct in6_addr *ip = side ? &session->addr2 : &session->addr1;
        if (defer->tree4[side]) {
            patricia_node_t *nodes[PATRICIA_MAXBITS + 1];
            int cnt;
            if (IN6_IS_ADDR_V4MAPPED(ip))
                cnt = patricia_search_all2(defer->tree4[side], ((u_char *)ip->s6_addr) + 12, 32, nodes, PATRICIA_MAXBITS + 1);
            else
                cnt = patricia_search_all2(defer->tree6[side], (u_char *)ip->s6_addr, 128, nodes, PATRICIA_MAXBITS + 1);
            for (int i = 0; i < cnt; i++)
                arkime_rules_run_field_set_rules(session, pos, nodes[i]->data, event);
        }
        if (defer->ports[side] && (session->ipProtocol == IPPROTO_TCP || session->ipProtocol == IPPROTO_UDP || session->ipProtocol == IPPROTO_SCTP)) {
            GPtrArray *rules = g_hash_table_lookup(defer->ports[side], GINT_TO_POINTER(side ? session->port2 : session->port1));
            if (rules)
                arkime_rules_run_field_set_rules(session, pos, rules, event);
        }
    }

    if (!defer->nfields)
        return;
    event->only = defer->rules;
    for (int i = 0; i < defer->nfields; i++)
        arkime_rules_defer_values(session, pos, info, defer->fields[i], event);
    event->only = NULL;
}
/******************************************************************************/
void arkime_rules_run_field_set(ArkimeSession_t *session, int pos, const gpointer value)
{
    const ArkimeRulesInfo_t *info = ARKIME_THREAD_ATOMIC_LOAD(current);
    ArkimeRulesSetEvent_t event;
    event.value = value;
    event.num = 0;
    event.more = NULL;
    event.ngot = 0;
    event.only = NULL;

    if (ARKIME_FIELD_TYPE_IS_IP(config.fields[pos]->type)) {

        patricia_node_t *nodes[PATRICIA_MAXBITS + 1];

        int cnt = 0;
        if (IN6_IS_ADDR_V4MAPPED((struct in6_addr *)value)) {
            if (info->fieldsTree4[pos])
                cnt = patricia_search_all2(info->fieldsTree4[pos], ((u_char *)value) + 12, 32, nodes, PATRICIA_MAXBITS + 1);
        } else {
            if (info->fieldsTree6[pos])
                cnt = patricia_search_all2(info->fieldsTree6[pos], (u_char *)value, 128, nodes, PATRICIA_MAXBITS + 1);
        }

        // These are all the possible rules that match
        for (int i = 0; i < cnt; i++) {
            arkime_rules_run_field_set_rules(session, pos, nodes[i]->data, &event);
        }
    } else {
        GPtrArray *rules;

        // See if this value matches anything in our matching list
        if (info->fieldsMatch[pos]) {
            GHashTableIter         iter;

            g_hash_table_iter_init(&iter, info->fieldsMatch[pos]);
            if (ARKIME_FIELD_TYPE_IS_INT(config.fields[pos]->type)) {
                uint64_t               num;

                while (g_hash_table_iter_next(&iter, (gpointer *)&num, (gpointer *)&rules)) {
                    ArkimeRuleIntMatch_t match;
                    match.num = num;
                    uint32_t test = (uint32_t)(long)value;
                    if (test >= match.min && test <= match.max) {
                        arkime_rules_run_field_set_rules(session, pos, rules, &event);
                    }
                }
            } else {
                arkime_rules_lits_scan(session, pos, info->fieldsLits[pos], value, &event);
            }
        }

        // See if this value is in the hash table of values we are watching for
        if (info->fieldsHash[pos]) {
            rules = g_hash_table_lookup(info->fieldsHash[pos], value);
            if (rules)
                arkime_rules_run_field_set_rules(session, pos, rules, &event);
        }

        if (info->fieldsDefer[pos]) {
            const ArkimeRulesDefer_t *defer = g_hash_table_lookup(info->fieldsDefer[pos], value);
            if (defer)
                arkime_rules_defer_run(session, pos, info, defer, &event);
        }
    }

    if (info->fieldsAny[pos])
        arkime_rules_run_field_set_rules(session, pos, info->fieldsAny[pos], &event);

    if (event.more)
        g_hash_table_destroy(event.more);
}
/******************************************************************************/
void arkime_rules_run_session_setup(ArkimeSession_t *session, ArkimePacket_t *packet)
{
    const ArkimeRulesInfo_t *info = ARKIME_THREAD_ATOMIC_LOAD(current);
    const GPtrArray *rules = info->rules[ARKIME_RULE_TYPE_SESSION_SETUP];
    const GArray *cands = arkime_rules_candidates(info->guards[ARKIME_RULE_TYPE_SESSION_SETUP], session, &candBufs[ARKIME_RULE_TYPE_SESSION_SETUP][session->thread]);
    const guint n = cands ? cands->len : rules->len;
    for (guint c = 0; c < n; c++) {
        ArkimeRule_t *rule = g_ptr_array_index(rules, cands ? g_array_index(cands, uint32_t, c) : c);
        if (rule->prog) {
            if (arkime_rulesv2_eval(rule->prog, session, packet))
                arkime_rules_match(session, rule, packet, -1, NULL);
        } else if (rule->bpf) {
            const int dltIndex = arkime_packet_dlt_index(packet);
            if (dltIndex < 0)
                continue;
            struct bpf_program *bpfp = ARKIME_THREAD_ATOMIC_LOAD(rule->bpfp[dltIndex]);
            if (bpfp && bpfp->bf_len && pcap_offline_filter(bpfp, &(struct pcap_pkthdr){.caplen = packet->pktlen, .len = packet->pktlen}, packet->pkt)) {
                arkime_rules_match(session, rule, packet, -1, NULL);
            }
        }
    }
}
/******************************************************************************/
void arkime_rules_run_after_classify(ArkimeSession_t *session)
{
    const ArkimeRulesInfo_t *info = ARKIME_THREAD_ATOMIC_LOAD(current);
    const GPtrArray *rules = info->rules[ARKIME_RULE_TYPE_AFTER_CLASSIFY];
    const GArray *cands = arkime_rules_candidates(info->guards[ARKIME_RULE_TYPE_AFTER_CLASSIFY], session, &candBufs[ARKIME_RULE_TYPE_AFTER_CLASSIFY][session->thread]);
    const guint n = cands ? cands->len : rules->len;
    for (guint c = 0; c < n; c++) {
        ArkimeRule_t *rule = g_ptr_array_index(rules, cands ? g_array_index(cands, uint32_t, c) : c);
        if (rule->prog && arkime_rulesv2_eval(rule->prog, session, NULL))
            arkime_rules_match(session, rule, NULL, -1, NULL);
    }
}
/******************************************************************************/
void arkime_rules_run_before_save(ArkimeSession_t *session, int final)
{
    final = 1 << final;
    const ArkimeRulesInfo_t *info = ARKIME_THREAD_ATOMIC_LOAD(current);
    const GPtrArray *rules = info->rules[ARKIME_RULE_TYPE_BEFORE_SAVE];
    const GArray *cands = arkime_rules_candidates(info->guards[ARKIME_RULE_TYPE_BEFORE_SAVE], session, &candBufs[ARKIME_RULE_TYPE_BEFORE_SAVE][session->thread]);
    const guint n = cands ? cands->len : rules->len;
    for (guint c = 0; c < n; c++) {
        ArkimeRule_t *rule = g_ptr_array_index(rules, cands ? g_array_index(cands, uint32_t, c) : c);
        if ((rule->saveFlags & final) == 0) {
            continue;
        }

        if (rule->prog && arkime_rulesv2_eval(rule->prog, session, NULL))
            arkime_rules_match(session, rule, NULL, -1, NULL);
    }
}
/******************************************************************************/
void arkime_rules_session_create(ArkimeSession_t *session)
{
    switch (session->ipProtocol) {
    case IPPROTO_SCTP:
    case IPPROTO_TCP:
    case IPPROTO_UDP:
        if (config.fields[srcPortField]->ruleEnabled)
            arkime_rules_run_field_set(session, srcPortField, (gpointer)(long)session->port1);
        if (config.fields[dstPortField]->ruleEnabled)
            arkime_rules_run_field_set(session, dstPortField, (gpointer)(long)session->port2);
    // NO BREAK because TCP/UDP/SCTP have ip also
    // fall through
    case IPPROTO_ESP:
    case IPPROTO_ICMP:
    case IPPROTO_ICMPV6:
        if (config.fields[srcIpField]->ruleEnabled)
            arkime_rules_run_field_set(session, srcIpField, &session->addr1);
        if (config.fields[dstIpField]->ruleEnabled)
            arkime_rules_run_field_set(session, dstIpField, &session->addr2);
        break;
    }
}
/******************************************************************************/
void arkime_rules_stats()
{
    int header = 0;

    for (int t = 0; t < ARKIME_RULE_TYPE_NUM; t++) {
        for (guint r = 0; r < current->rules[t]->len; r++) {
            const ArkimeRule_t *rule = g_ptr_array_index(current->rules[t], r);
            if (rule->matched) {
                if (!header) {
                    printf("%-35s %-30s %s\n", "File", "Rule", "Matched");
                    header = 1;
                }
                printf("%-35s %-30s %" PRIu64 "\n",
                       rule->filename,
                       rule->name,
                       rule->matched);
            }
        }
    }
}
/******************************************************************************/
#define ARKIME_RULES_SUFFIXES ".rules.yml;.rules.yaml;.sigma.yml;.sigma.yaml"
void arkime_rules_init()
{
    // Rules files in detectionsDir are loaded below, not by the file loader
    arkime_register_load_extension(".rules.yml", NULL);
    arkime_register_load_extension(".rules.yaml", NULL);
    arkime_register_load_extension(".sigma.yml", NULL);
    arkime_register_load_extension(".sigma.yaml", NULL);

    gsize keysLen = 0;
    gchar **keys = arkime_config_section_keys(NULL, "sigma-fields", &keysLen);
    if (keys) {
        sigmaConfigFields = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, g_free);
        for (gsize k = 0; k < keysLen; k++)
            g_hash_table_insert(sigmaConfigFields, keys[k], arkime_config_section_str(NULL, "sigma-fields", keys[k], ""));
        g_free(keys); // NOT g_strfreev, the hash has the keys
    }

    rulesFiles = arkime_config_str_list(NULL, "rulesFiles", NULL);

    // Not set, use the etc (admin's) and share (installed default.rules.yml) directories that exist,
    // missing is just no rules. This runs after the privilege drop, so if dropUser can't read one
    // warn and skip it instead.
    if (!rulesFiles) {
        const char *defaultDirs[] = {CONFIG_PREFIX "/etc", CONFIG_PREFIX "/share"};
        GPtrArray *dirs = g_ptr_array_new();
        for (guint i = 0; i < G_N_ELEMENTS(defaultDirs); i++) {
            GError *error = NULL;
            GDir *dir = g_dir_open(defaultDirs[i], 0, &error);
            if (dir) {
                g_dir_close(dir);
                g_ptr_array_add(dirs, g_strdup(defaultDirs[i]));
            } else {
                if (!g_error_matches(error, G_FILE_ERROR, G_FILE_ERROR_NOENT))
                    LOG("WARNING - Not loading rules from %s, set rulesFiles= to silence: %s", defaultDirs[i], arkime_gerror_message(error));
                g_error_free(error);
            }
        }
        if (dirs->len > 0) {
            g_ptr_array_add(dirs, NULL);
            rulesFiles = (char **)g_ptr_array_free(dirs, FALSE);
        } else {
            g_ptr_array_free(dirs, TRUE);
        }
    }

    // Rules files in detectionsDir load without being listed, like its scripts
    GPtrArray *entries = g_ptr_array_new();
    for (int i = 0; rulesFiles && rulesFiles[i]; i++)
        g_ptr_array_add(entries, rulesFiles[i]);
    for (int d = 0; config.detectionsDir && config.detectionsDir[d]; d++) {
        if (g_file_test(config.detectionsDir[d], G_FILE_TEST_IS_DIR))
            g_ptr_array_add(entries, g_strdup(config.detectionsDir[d]));
    }
    g_free(rulesFiles); // NOT g_strfreev, the strings moved to entries
    if (entries->len > 0) {
        g_ptr_array_add(entries, NULL);
        rulesFiles = (char **)g_ptr_array_free(entries, FALSE);
    } else {
        g_ptr_array_free(entries, TRUE);
        rulesFiles = NULL;
    }

    srcPortField = arkime_field_by_exp("port.src");
    srcIpField = arkime_field_by_exp("ip.src");
    dstPortField = arkime_field_by_exp("port.dst");
    dstIpField = arkime_field_by_exp("ip.dst");

    // arkime_rules_session_create runs fieldSet for these
    arkime_field_internal_sets_rules(srcPortField);
    arkime_field_internal_sets_rules(srcIpField);
    arkime_field_internal_sets_rules(dstPortField);
    arkime_field_internal_sets_rules(dstIpField);

    // Before the rules, so they load tuned
    arkime_rules_tuning_init();

    if (rulesFiles) {
        arkime_config_monitor_dir_files("rules files", rulesFiles, ARKIME_RULES_SUFFIXES, arkime_rules_load, NULL);
    } else
        arkime_rules_load_complete();
    arkime_rules_tuning_report();
    rulesStarted = TRUE;
}
/******************************************************************************/
void arkime_rules_exit()
{
    g_strfreev(tuningFiles);
    g_strfreev(tuningPaths);
    g_free(tuningSnapshot);
    g_strfreev(rulesFiles);
    g_strfreev(rulesLoaded);
    if (sigmaConfigFields)
        g_hash_table_destroy(sigmaConfigFields);
    for (int t = 0; t < ARKIME_RULE_TYPE_NUM; t++) {
        for (int i = 0; i < ARKIME_MAX_PACKET_THREADS; i++) {
            if (candBufs[t][i])
                g_array_free(candBufs[t][i], TRUE);
        }
    }
}
