/******************************************************************************/
/* field.c  -- Functions dealing with declaring fields
 *
 * Copyright 2012-2017 AOL Inc. All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 */
#include "arkime.h"
#include "arkimefmt.h"
#include <stdarg.h>
#include <arpa/inet.h>
#include <math.h>
#include "patricia.h"

extern ArkimeConfig_t        config;
extern ArkimeProtocol_t      mProtocols[ARKIME_MPROTOCOL_MAX];

LOCAL HASH_VAR(d_, fieldsByDb, ArkimeFieldInfo_t, 307);
LOCAL HASH_VAR(e_, fieldsByExp, ArkimeFieldInfo_t, 307);

#define ARKIME_FIELD_SPECIAL_STOP_SPI      -2
#define ARKIME_FIELD_SPECIAL_STOP_PCAP     -3
#define ARKIME_FIELD_SPECIAL_MIN_SAVE      -4
#define ARKIME_FIELD_SPECIAL_DROP_SRC      -5
#define ARKIME_FIELD_SPECIAL_DROP_DST      -6
#define ARKIME_FIELD_SPECIAL_DROP_SESSION  -7
#define ARKIME_FIELD_SPECIAL_STOP_YARA     -8
#define ARKIME_FIELD_SPECIAL_CLOSE_NOW     -9
#define ARKIME_FIELD_SPECIAL_FLIP_SRC_DST  -10
#define ARKIME_FIELD_SPECIAL_MAX_PACKETS   -11
#define ARKIME_FIELD_SPECIAL_MIN           -11

LOCAL va_list empty_va_list;

// A byte that isn't valid UTF-8 is saved as 2, and Lucene rejects a document with a term over 32766 bytes
#define ARKIME_FIELD_MAX_ELEMENT_SIZE 16383

GHashTable *groupName2Num;

int16_t fieldOpsRemap[ARKIME_FIELDS_MAX][ARKIME_FIELDS_MAX];

/******************************************************************************/
#define JSON_SIZE_INCR(incr) \
    do { \
        field->jsonSize += (incr); \
        if (field->jsonSize > ARKIME_FIELD_MAX_JSON_SIZE) \
            session->midSave = 1; \
    } while (0)

/******************************************************************************/
void arkime_field_by_exp_add_special(const char *exp, int pos)
{
    ArkimeFieldInfo_t *info = ARKIME_TYPE_ALLOC0(ArkimeFieldInfo_t);
    info->expression = g_strdup(exp);
    info->pos = pos;
    HASH_ADD(e_, fieldsByExp, info->expression, info);
}
/******************************************************************************/
// Internal fields grow down towards the normal fields, which grow up
LOCAL int arkime_field_internal_pos()
{
    const int pos = ARKIME_THREAD_DECRNEW(config.minInternalField);
    if (pos <= config.maxDbField) {
        LOGEXIT("ERROR - Too many fields, %d normal and %d internal, the most is %d", config.maxDbField, ARKIME_FIELDS_MAX - pos, ARKIME_FIELDS_MAX);
    }
    return pos;
}
/******************************************************************************/
int arkime_field_by_exp_add_internal(const char *exp, ArkimeFieldType type, ArkimeFieldGetFunc getCb, ArkimeFieldSetFunc setCb)
{
    ArkimeFieldInfo_t *info = ARKIME_TYPE_ALLOC0(ArkimeFieldInfo_t);
    info->expression   = g_strdup(exp);
    info->pos          = arkime_field_internal_pos();
    info->type         = type;
    info->getCb        = getCb;
    info->setCb        = setCb;
    config.fields[info->pos] = info;
    HASH_ADD(e_, fieldsByExp, info->expression, info);

    return info->pos;
}
/******************************************************************************/
LOCAL void arkime_field_by_exp_add_count(const char *exp, int cntForPos)
{
    // Fake fields don't actually have a cnt
    if (cntForPos == -1) {
        return;
    }

    // WISE can define the same field many times, each would use up another position
    ArkimeFieldInfo_t *info = 0;
    HASH_FIND(e_, fieldsByExp, exp, info);
    if (info) {
        return;
    }

    info = ARKIME_TYPE_ALLOC0(ArkimeFieldInfo_t);
    info->expression   = g_strdup(exp);
    info->pos          = arkime_field_internal_pos();
    info->cntForPos    = cntForPos;
    info->type         = ARKIME_FIELD_TYPE_INT;
    config.fields[info->pos] = info;
    HASH_ADD(e_, fieldsByExp, info->expression, info);
}
/******************************************************************************/
LOCAL int arkime_field_exp_cmp(const char *key, const ArkimeFieldInfo_t *element)
{
    return strcmp(key, element->expression) == 0;
}
/******************************************************************************/
// Same JSON array text, ignoring whitespace outside strings since Postgres jsonb adds a space after commas
LOCAL gboolean arkime_field_json_same(const char *a, const char *b)
{
    gboolean inString = FALSE;
    while (1) {
        if (!inString) {
            while (*a == ' ')
                a++;
            while (*b == ' ')
                b++;
        }
        if (*a != *b)
            return FALSE;
        if (!*a)
            return TRUE;
        if (*a == '\\' && inString) {
            a++;
            b++;
            if (*a != *b)
                return FALSE;
            if (!*a)
                return TRUE;
        } else if (*a == '"') {
            inString = !inString;
        }
        a++;
        b++;
    }
}
/******************************************************************************/
LOCAL void arkime_field_free_info(ArkimeFieldInfo_t *info)
{
    g_free(info->dbFieldFull);
    g_free(info->expression);
    g_free(info->group);
    g_free(info->kind);
    g_free(info->category);
    g_free(info->transform);
    g_free(info->aliases);
    g_free(info->friendlyName);
    g_free(info->requiredRight);
    ARKIME_TYPE_FREE(ArkimeFieldInfo_t, info);
}
/******************************************************************************/
// The key at out[i] is exactly _str, so "type" doesn't also match "type2"
#define FIELD_KEY_IS(_str) (out[i + 1] == sizeof(_str) - 1 && memcmp(_str, data + out[i], sizeof(_str) - 1) == 0)

void arkime_field_define_json(const uint8_t *expression, int expression_len, const uint8_t *data, int data_len)
{
    ArkimeFieldInfo_t *info = ARKIME_TYPE_ALLOC0(ArkimeFieldInfo_t);
    uint32_t           out[4 * 100]; // Can have up to 100 elements at any level
    int                disabled = 0;
    int                fieldECS = -1;

    if (js0n(data, data_len, out, sizeof(out)) != 0) {
        LOGEXIT("ERROR - Parse error for >%.*s<\n", data_len, data);
    }

    info->expression = g_strndup((char *)expression, expression_len);
    for (int i = 0; out[i] && out[i + 2]; i += 4) {
        if (FIELD_KEY_IS("group")) {
            g_free(info->group);
            info->group = g_strndup((char *)data + out[i + 2], out[i + 3]);
        } else if (FIELD_KEY_IS("dbField2")) {
            g_free(info->dbFieldFull);
            info->dbFieldFull = info->dbField = g_strndup((char *)data + out[i + 2], out[i + 3]);
            info->dbFieldLen  = out[i + 3];
        } else if (FIELD_KEY_IS("fieldECS")) {
            // The viewer uses fieldECS over dbField2, applied after the loop so key order can't matter
            fieldECS = i;
        } else if (FIELD_KEY_IS("type")) {
            g_free(info->kind);
            info->kind = g_strndup((char *)data + out[i + 2], out[i + 3]);
        } else if (FIELD_KEY_IS("category")) {
            g_free(info->category);
            info->category = g_strndup((char *)data + out[i + 2], out[i + 3]);
        } else if (FIELD_KEY_IS("transform")) {
            g_free(info->transform);
            info->transform = g_strndup((char *)data + out[i + 2], out[i + 3]);
        } else if (FIELD_KEY_IS("aliases")) {
            g_free(info->aliases);
            info->aliases = g_strndup((char *)data + out[i + 2], out[i + 3]);
        } else if (FIELD_KEY_IS("friendly") || FIELD_KEY_IS("friendlyName")) {
            g_free(info->friendlyName);
            info->friendlyName = g_strndup((char *)data + out[i + 2], out[i + 3]);
        } else if (FIELD_KEY_IS("requiredRight")) {
            g_free(info->requiredRight);
            info->requiredRight = g_strndup((char *)data + out[i + 2], out[i + 3]);
        } else if (FIELD_KEY_IS("disabled")) {
            if (strncmp((char *)data + out[i + 2], "true", 4) == 0) {
                disabled = 1;
            }
        }
    }

    if (fieldECS >= 0) {
        g_free(info->dbFieldFull);
        info->dbFieldFull = info->dbField = g_strndup((char *)data + out[fieldECS + 2], out[fieldECS + 3]);
        info->dbFieldLen  = out[fieldECS + 3];
    }

    if (!info->dbField) {
        LOG("WARNING - Field %s has no dbField2 or fieldECS, skipping", info->expression);
        arkime_field_free_info(info);
        return;
    }

    if (!info->kind) {
        LOG("WARNING - Field %s has no type, skipping", info->expression);
        arkime_field_free_info(info);
        return;
    }

    if (strncmp(info->kind, "lo", 2) == 0) {
        info->strKind = ARKIME_FIELD_STRKIND_LOWER;
    } else if (strncmp(info->kind, "up", 2) == 0) {
        info->strKind = ARKIME_FIELD_STRKIND_UPPER;
    }

    // Ignore old style http.request/http.response, will remove in the future
    if (g_str_has_prefix(info->dbFieldFull, "http.request-") && !g_str_has_prefix(info->expression, "http.request.")) {
        arkime_db_delete_field(info->expression);
        arkime_field_free_info(info);
        return;
    }

    if (g_str_has_prefix(info->dbFieldFull, "http.response-") && !g_str_has_prefix(info->expression, "http.response.")) {
        arkime_db_delete_field(info->expression);
        arkime_field_free_info(info);
        return;
    }

    if (disabled)
        info->flags    |= ARKIME_FIELD_FLAG_DISABLED;
    else
        info->flags    &= ~ARKIME_FIELD_FLAG_DISABLED;

    info->pos = -1;
    HASH_ADD(d_, fieldsByDb, info->dbField, info);
    HASH_ADD(e_, fieldsByExp, info->expression, info);

    return;
}
/******************************************************************************/
int arkime_field_define_text_full(const char *field, const char *text, int *shortcut)
{
    int count = 0;
    int nolinked = 0;
    int noutf8 = 0;
    int fake = 0;
    const char *kind = 0;
    const char *help = 0;
    const char *db = 0;
    const char *group = 0;
    const char *friendly = 0;
    const char *category = 0;
    const char *transform = 0;
    const char *aliases = 0;

    if (config.debug)
        LOG("Parsing %s", text);
    char **elements = g_strsplit(text, ";", 0);
    for (int e = 0; elements[e]; e++) {
        char *colon = strchr(elements[e], ':');
        if (!colon)
            continue;
        *colon = 0;
        colon++;
        if (strcmp(elements[e], "field") == 0)
            field = colon;
        else if (strcmp(elements[e], "kind") == 0)
            kind = colon;
        else if (strcmp(elements[e], "group") == 0)
            group = colon;
        else if (strcmp(elements[e], "count") == 0)
            count = strcmp(colon, "true") == 0;
        else if (strcmp(elements[e], "nolinked") == 0)
            nolinked = strcmp(colon, "true") == 0;
        else if (strcmp(elements[e], "noutf8") == 0)
            noutf8 = strcmp(colon, "true") == 0;
        else if (strcmp(elements[e], "fake") == 0 || strcmp(elements[e], "viewerOnly") == 0)
            fake = strcmp(colon, "true") == 0;
        else if (strcmp(elements[e], "friendly") == 0 || strcmp(elements[e], "friendlyName") == 0)
            friendly = colon;
        else if (strcmp(elements[e], "db") == 0)
            db = colon;
        else if (strcmp(elements[e], "help") == 0)
            help = colon;
        else if (strcmp(elements[e], "category") == 0)
            category = colon;
        else if (strcmp(elements[e], "transform") == 0)
            transform = colon;
        else if (strcmp(elements[e], "aliases") == 0)
            aliases = colon;
        else if (strcmp(elements[e], "shortcut") == 0) {
            if (shortcut)
                *shortcut = atoi(colon);
        }

    }

    if (!field) {
        LOG("Didn't find field 'field:' in '%s'", text);
        g_strfreev(elements);
        return -1;
    }

    if (!db) {
        int pos = arkime_field_by_exp_ignore_error(field);
        if (pos == -1)
            LOG("ERROR - Field '%s' isn't already defined and there is no 'db:' in '%s'", field, text);
        g_strfreev(elements);
        return pos;
    }

    if (!kind) {
        LOG("Didn't find field 'kind:' in '%s'", text);
        g_strfreev(elements);
        return -1;
    }

    if (strstr(kind, "termfield") != 0 && strstr(db, "-term") != 0) {
        LOG("ERROR - db field %s for %s should NOT end with -term in '%s' with Arkime 1.0", kind, db, text);
        g_strfreev(elements);
        return -1;
    }

    char groupbuf[100];
    if (!group) {
        const char *dot = strchr(field, '.');
        if (dot) {
            if (dot - field >= (int)sizeof(groupbuf) - 1) {
                LOG("ERROR - field '%s' too long", field);
                g_strfreev(elements);
                return -1;
            }
            memcpy(groupbuf, field, dot - field);
            groupbuf[dot - field] = 0;
            group = groupbuf;
        } else {
            group = "general";
        }
    }

    if (!friendly)
        friendly = field;

    if (!help)
        help = field;

    ArkimeFieldType type;
    int flags = 0;
    if (strcmp(kind, "integer") == 0 ||
        strcmp(kind, "seconds") == 0) {
        type = ARKIME_FIELD_TYPE_INT_GHASH;
    } else if (strcmp(kind, "ip") == 0) {
        type = ARKIME_FIELD_TYPE_IP_GHASH;
        if (!category)
            category = "ip";
    } else if (strcmp(kind, "float") == 0) {
        type = ARKIME_FIELD_TYPE_FLOAT_GHASH;
    } else {
        type = ARKIME_FIELD_TYPE_STR_HASH;
    }

    if (count)
        flags |= ARKIME_FIELD_FLAG_CNT;

    if (!nolinked)
        flags |= ARKIME_FIELD_FLAG_LINKED_SESSIONS;

    if (!noutf8 && type == ARKIME_FIELD_TYPE_STR_HASH)
        flags |= ARKIME_FIELD_FLAG_FORCE_UTF8;

    if (fake)
        flags |= ARKIME_FIELD_FLAG_FAKE;

    // The definition can come from WISE or a tagger list, so running out of fields can't be fatal here
    // Only look, arkime_field_by_exp_ignore_error would give a field from the db a position and a guessed type
    ArkimeFieldInfo_t *info = 0;
    HASH_FIND(d_, fieldsByDb, db, info);
    if (!fake && (!info || info->pos == -1) && ARKIME_THREAD_ATOMIC_LOAD(config.maxDbField) + 1 >= config.minInternalField) {
        LOG_RATE(60, "ERROR - Too many fields %d, ignoring field '%s'", config.maxDbField, field);
        g_strfreev(elements);
        return -1;
    }

    int pos =  arkime_field_define(group, kind, field, friendly, db, help, type, flags, "category", category, "transform", transform, "aliases", aliases, (char *)NULL);
    g_strfreev(elements);
    return pos;
}
/******************************************************************************/
int arkime_field_define_text(const char *text, int *shortcut)
{
    return arkime_field_define_text_full(NULL, text, shortcut);
}
/******************************************************************************/
/* Changes ... to va_list */
/*static void arkime_session_add_field_proxy(char *group, char *kind, char *expression, char *friendlyName, char *dbField, char *help, ...)
{
    va_list args;
    va_start(args, help);
    arkime_db_add_field(group, kind, expression, friendlyName, dbField, help, TRUE, args);
    va_end(args);
}*/
/******************************************************************************/
LOCAL int arkime_field_group_num(const char *group, int len)
{
    static int maxGroupNum = 0;
    char       groupName[100];

    if (len + 1 >= (int)sizeof(groupName)) {
        LOG("ERROR - field '%s' too long", group);
        return 0;
    }
    memcpy(groupName, group, len);
    groupName[len] = 0;

    long groupNum = (long)g_hash_table_lookup(groupName2Num, groupName);
    if (groupNum != 0) {
        return groupNum;
    }

    groupNum = ARKIME_THREAD_INCRNEW(maxGroupNum);
    g_hash_table_insert(groupName2Num, g_strdup(groupName), (gpointer)groupNum);
    return groupNum;
}
/******************************************************************************/
// Names can come from WISE and ES and are used raw as JSON keys and values
LOCAL gboolean arkime_field_valid_name(const char *name)
{
    if (!name || !*name)
        return FALSE;

    for (; *name; name++) {
        if (!g_ascii_isalnum(*name) && *name != '.' && *name != '_' && *name != '-' && *name != '@')
            return FALSE;
    }
    return TRUE;
}
/******************************************************************************/
int arkime_field_define(const char *group, const char *kind, const char *expression, const char *friendlyName, const char *dbField, const char *help, ArkimeFieldType type, int flags, ...)
{
    char dbField2[100];
    char expression2[1000];
    char friendlyName2[1000];
    char help2[1000];

    if (!arkime_field_valid_name(expression) || !arkime_field_valid_name(dbField)) {
        LOG("ERROR - Ignoring field '%s' db '%s', only letters, numbers, '.', '_', '-' and '@' are allowed", expression, dbField);
        return -1;
    }

    ArkimeFieldInfo_t *minfo = 0;
    HASH_FIND(d_, fieldsByDb, dbField, minfo);

    const char *category = NULL;
    const char *transform = NULL;
    const char *aliases = NULL;
    const char *requiredRight = NULL;
    va_list args;
    va_start(args, flags);
    while (1) {
        const char *field = va_arg(args, char *);
        if (!field) break;
        const char *value = va_arg(args, char *);
        if (strcmp(field, "category") == 0 && value) {
            category = value;
        } else if (strcmp(field, "transform") == 0 && value) {
            transform = value;
        } else if (strcmp(field, "aliases") == 0 && value) {
            aliases = value;
        } else if (strcmp(field, "requiredRight") == 0 && value) {
            requiredRight = value;
        }
    }
    va_end(args);

    if (!minfo) {
        minfo = ARKIME_TYPE_ALLOC0(ArkimeFieldInfo_t);
        minfo->dbFieldFull = g_strdup(dbField);
        minfo->dbField     = minfo->dbFieldFull;
        minfo->dbFieldLen  = strlen(minfo->dbField);
        minfo->pos         = -1;
        minfo->friendlyName = g_strdup(friendlyName);
        minfo->expression  = g_strdup(expression);
        minfo->group       = g_strdup(group);
        minfo->kind        = g_strdup(kind);
        if (aliases)
            minfo->aliases = g_strdup(aliases);
        if (category)
            minfo->category = g_strdup(category);
        if (transform)
            minfo->transform = g_strdup(transform);
        if (requiredRight)
            minfo->requiredRight = g_strdup(requiredRight);
        HASH_ADD(d_, fieldsByDb, minfo->dbField, minfo);
        HASH_ADD(e_, fieldsByExp, minfo->expression, minfo);

        if ((flags & ARKIME_FIELD_FLAG_NODB) == 0) {
            va_list args2;
            va_start(args2, flags);
            arkime_db_add_field(group, kind, expression, friendlyName, dbField, help, TRUE, args2);
            va_end(args2);
        }

        if (strncmp(kind, "lo", 2) == 0) {
            minfo->strKind = ARKIME_FIELD_STRKIND_LOWER;
        } else if (strncmp(kind, "up", 2) == 0) {
            minfo->strKind = ARKIME_FIELD_STRKIND_UPPER;
        }
    } else {
        flags |= (minfo->flags & ARKIME_FIELD_FLAG_DISABLED);

        // If we already have a pos can't be a fake field later
        if (minfo->pos != -1 && (flags & ARKIME_FIELD_FLAG_FAKE)) {
            return minfo->pos;
        }

        if (strcmp(kind, minfo->kind) != 0) {
            // termfield, lotermfield and uptermfield only differ in how the search value is cased,
            // the stored mapping is the same, so that switch is safe to make
            if (g_str_has_suffix(kind, "termfield") && g_str_has_suffix(minfo->kind, "termfield")) {
                LOG("UPDATING - Field type to '%s' from '%s' for field '%s'", kind, minfo->kind, expression);
                arkime_db_update_field(expression, "type", kind);
                g_free(minfo->kind);
                minfo->kind = g_strdup(kind);
                if (strncmp(kind, "lo", 2) == 0) {
                    minfo->strKind = ARKIME_FIELD_STRKIND_LOWER;
                } else if (strncmp(kind, "up", 2) == 0) {
                    minfo->strKind = ARKIME_FIELD_STRKIND_UPPER;
                } else {
                    minfo->strKind = ARKIME_FIELD_STRKIND_NORMAL;
                }
            } else {
                LOG("WARNING - Field kind in db '%s' doesn't match field kind '%s' in capture for field '%s'", minfo->kind, kind, expression);
            }
        }
        if (category && (!minfo->category || !arkime_field_json_same(category, minfo->category))) {
            LOG("UPDATING - Field category to '%s' from '%s' for field '%s'", category, minfo->category, expression);
            arkime_db_update_field(expression, "category", category);
        }
        if (transform && (!minfo->transform || strcmp(transform, minfo->transform) != 0)) {
            LOG("UPDATING - Field transform to '%s' from '%s' for field '%s'", transform, minfo->transform, expression);
            arkime_db_update_field(expression, "transform", transform);
        }
        if (aliases && (!minfo->aliases || !arkime_field_json_same(aliases, minfo->aliases))) {
            LOG("UPDATING - Field aliases to '%s' from '%s' for field '%s'", aliases, minfo->aliases, expression);
            arkime_db_update_field(expression, "aliases", aliases);
        }
        if (friendlyName && (!minfo->friendlyName || strcmp(friendlyName, minfo->friendlyName) != 0)) {
            LOG("UPDATING - Field friendlyName to '%s' from '%s' for field '%s'", friendlyName, minfo->friendlyName, expression);
            arkime_db_update_field(expression, "friendlyName", friendlyName);
        }
        // Only when the db has none, a different one was picked by an admin
        if (requiredRight && (!minfo->requiredRight || !minfo->requiredRight[0])) {
            LOG("UPDATING - Field requiredRight to '%s' for field '%s'", requiredRight, expression);
            arkime_db_update_field(expression, "requiredRight", requiredRight);
        }
    }

    if (minfo->pos != -1) {
        // Once storage is assigned the type/flags can't change - the session
        // field union and db.c save code depend on them staying fixed
        if (minfo->type != type) {
            LOG("WARNING - Field '%s' (db:%s) is already defined with a different type, ignoring type change", expression, minfo->dbFieldFull);
        }
        type  = minfo->type;
        flags = minfo->flags;
    }

    minfo->type     = type;
    minfo->flags    = flags;

    if ((flags & ARKIME_FIELD_FLAG_FAKE) == 0) {
        if (minfo->pos == -1) {
            minfo->pos = ARKIME_THREAD_INCROLD(config.maxDbField);
            if (config.maxDbField >= config.minInternalField) {
                LOGEXIT("ERROR - Max Fields is too large %d", config.maxDbField);
            }
        }

        config.fields[minfo->pos] = minfo;

        // Change leading part to dbGroup
        const char *firstdot = strchr(minfo->dbField, '.');
        if (firstdot) {
            minfo->dbGroupNum = arkime_field_group_num(minfo->dbField, (firstdot - minfo->dbField) + 1);
            minfo->dbGroup = minfo->dbField;
            minfo->dbGroupLen = firstdot - minfo->dbField;
            minfo->dbField += (firstdot - minfo->dbField) + 1;
            minfo->dbFieldLen = strlen(minfo->dbField);
        }
    }

    if (flags & ARKIME_FIELD_FLAG_NODB)
        return minfo->pos;

    ArkimeFieldInfo_t *info;
    if (flags & ARKIME_FIELD_FLAG_CNT) {
        snprintf(dbField2, sizeof(dbField2), "%sCnt", dbField);
        HASH_FIND(d_, fieldsByDb, dbField2, info);
        if (!info) {
            snprintf(expression2, sizeof(expression2), "%s.cnt", expression);
            snprintf(friendlyName2, sizeof(friendlyName2), "%s Cnt", friendlyName);
            snprintf(help2, sizeof(help2), "Unique number of %s", help);
            arkime_db_add_field(group, "integer", expression2, friendlyName2, dbField2, help2, FALSE, empty_va_list);
            arkime_field_by_exp_add_count(expression2, minfo->pos);
        }
    } else if (flags & ARKIME_FIELD_FLAG_ECS_CNT) {
        snprintf(dbField2, sizeof(dbField2), "%s-cnt", dbField);
        HASH_FIND(d_, fieldsByDb, dbField2, info);
        if (!info) {
            snprintf(expression2, sizeof(expression2), "%s.cnt", expression);
            snprintf(friendlyName2, sizeof(friendlyName2), "%s Cnt", friendlyName);
            snprintf(help2, sizeof(help2), "Unique number of %s", help);
            arkime_db_add_field(group, "integer", expression2, friendlyName2, dbField2, help2, FALSE, empty_va_list);
            arkime_field_by_exp_add_count(expression2, minfo->pos);
        }
    }

    if (flags & ARKIME_FIELD_FLAG_FAKE) {
        // A fake *Tokens field is the analyzed copy of its source field (ES
        // fills it via copy_to); record the pairing so db.c can emit the
        // tokens itself for sessions stores without that machinery. The
        // source field must be defined before its Tokens field.
        if (g_str_has_suffix(dbField, "Tokens")) {
            const int srcLen = (int)strlen(dbField) - 6;
            for (int p = 0; p < config.maxDbField; p++) {
                if (config.fields[p] &&
                    strncmp(config.fields[p]->dbFieldFull, dbField, srcLen) == 0 &&
                    config.fields[p]->dbFieldFull[srcLen] == 0) {

                    const char *lastDot = strrchr(dbField, '.');
                    arkime_db_set_tokens_field(p, lastDot ? lastDot + 1 : dbField);
                    break;
                }
            }
        }
        HASH_REMOVE(d_, fieldsByDb, minfo);
        HASH_REMOVE(e_, fieldsByExp, minfo);
        arkime_field_free_info(minfo);
        return -1;
    }

    if (flags & ARKIME_FIELD_FLAG_IPPRE) {
        if (strncmp(expression, "ip.", 3) != 0 || strlen(dbField) < 2)
            LOGEXIT("ERROR - IPPRE field '%s' needs an expression starting with 'ip.' and a dbField ending with 'ip'", expression);
        int l = strlen(dbField) - 2;
        int fnlen = strlen(friendlyName);
        snprintf(dbField2, sizeof(dbField2), "%.*sGEO", l, dbField);
        HASH_FIND(d_, fieldsByDb, dbField2, info);
        if (!info) {
            snprintf(expression2, sizeof(expression2), "country.%s", expression + 3);
            snprintf(friendlyName2, sizeof(friendlyName2), "%.*s GEO", fnlen - 2, friendlyName);
            snprintf(help2, sizeof(help2), "GeoIP country string calculated from the %s", help);
            arkime_db_add_field(group, "uptermfield", expression2, friendlyName2, dbField2, help2, FALSE, empty_va_list);
        }

        snprintf(dbField2, sizeof(dbField2), "%.*sASN", l, dbField);
        HASH_FIND(d_, fieldsByDb, dbField2, info);
        if (!info) {
            snprintf(expression2, sizeof(expression2), "asn.%s", expression + 3);
            snprintf(friendlyName2, sizeof(friendlyName2), "%.*s ASN", fnlen - 2, friendlyName);
            snprintf(help2, sizeof(help2), "GeoIP ASN string calculated from the %s", help);
            arkime_db_add_field(group, "termfield", expression2, friendlyName2, dbField2, help2, FALSE, empty_va_list);
        }

        snprintf(dbField2, sizeof(dbField2), "%.*sRIR", l, dbField);
        HASH_FIND(d_, fieldsByDb, dbField2, info);
        if (!info) {
            snprintf(expression2, sizeof(expression2), "rir.%s", expression + 3);
            snprintf(friendlyName2, sizeof(friendlyName2), "%.*s RIR", fnlen - 2, friendlyName);
            snprintf(help2, sizeof(help2), "Regional Internet Registry string calculated from %s", help);
            arkime_db_add_field(group, "uptermfield", expression2, friendlyName2, dbField2, help2, FALSE, empty_va_list);
        }
    } else if (type == ARKIME_FIELD_TYPE_IP || type == ARKIME_FIELD_TYPE_IP_GHASH) {
        int l = strlen(dbField) - 2;
        snprintf(dbField2, sizeof(dbField2), "%.*sGEO", l, dbField);
        HASH_FIND(d_, fieldsByDb, dbField2, info);
        if (!info) {
            snprintf(expression2, sizeof(expression2), "%s.country", expression);
            snprintf(friendlyName2, sizeof(friendlyName2), "%s GEO", friendlyName);
            snprintf(help2, sizeof(help2), "GeoIP country string calculated from the %s", help);
            arkime_db_add_field(group, "uptermfield", expression2, friendlyName2, dbField2, help2, FALSE, empty_va_list);
        }

        snprintf(dbField2, sizeof(dbField2), "%.*sASN", l, dbField);
        HASH_FIND(d_, fieldsByDb, dbField2, info);
        if (!info) {
            snprintf(expression2, sizeof(expression2), "%s.asn", expression);
            snprintf(friendlyName2, sizeof(friendlyName2), "%s ASN", friendlyName);
            snprintf(help2, sizeof(help2), "GeoIP ASN string calculated from the %s", help);
            arkime_db_add_field(group, "termfield", expression2, friendlyName2, dbField2, help2, FALSE, empty_va_list);
        }

        snprintf(dbField2, sizeof(dbField2), "%.*sRIR", l, dbField);
        HASH_FIND(d_, fieldsByDb, dbField2, info);
        if (!info) {
            snprintf(expression2, sizeof(expression2), "%s.rir", expression);
            snprintf(friendlyName2, sizeof(friendlyName2), "%s RIR", friendlyName);
            snprintf(help2, sizeof(help2), "Regional Internet Registry string calculated from %s", help);
            arkime_db_add_field(group, "uptermfield", expression2, friendlyName2, dbField2, help2, FALSE, empty_va_list);
        }
    }
    return minfo->pos;
}
/******************************************************************************/
/* Mark an internal field whose parser calls ARKIME_RULES_RUN_FIELD_SET when it
 * gets a value, so fieldSet expression rules can trigger on it. */
void arkime_field_internal_sets_rules(int pos)
{
    // The types rules can read from an internal field's getCb
    switch (config.fields[pos]->type) {
    case ARKIME_FIELD_TYPE_INT:
    case ARKIME_FIELD_TYPE_INT_ARRAY:
    case ARKIME_FIELD_TYPE_INT_ARRAY_UNIQUE:
    case ARKIME_FIELD_TYPE_STR:
    case ARKIME_FIELD_TYPE_STR_ARRAY:
    case ARKIME_FIELD_TYPE_STR_GHASH:
    case ARKIME_FIELD_TYPE_IP:
        break;
    default:
        LOGEXIT("ERROR - rules can't read internal field %s, its type %d isn't supported", config.fields[pos]->expression, config.fields[pos]->type);
    }
    config.fields[pos]->runsFieldSet = 1;
}
/******************************************************************************/
int arkime_field_by_db(const char *dbField)
{
    ArkimeFieldInfo_t *info = 0;
    HASH_FIND(d_, fieldsByDb, dbField, info);
    if (!info || info->pos == -1)
        LOGEXIT("ERROR - dbField %s wasn't defined", dbField);

    return info->pos;
}
/******************************************************************************/
int arkime_field_by_exp(const char *exp)
{
    ArkimeFieldInfo_t *info = 0;
    HASH_FIND(e_, fieldsByExp, exp, info);
    if (info) {
        if (info->pos != -1)
            return info->pos;

        // Need to change from field we just know about to real field
        if (strcmp(info->kind, "integer") == 0 || strcmp(info->kind, "seconds") == 0) {
            info->type = ARKIME_FIELD_TYPE_INT_HASH;
        } else if (strcmp(info->kind, "ip") == 0) {
            info->type = ARKIME_FIELD_TYPE_IP_GHASH;
        } else {
            info->type = ARKIME_FIELD_TYPE_STR_HASH;
        }
        info->pos = ARKIME_THREAD_INCROLD(config.maxDbField);
        if (config.maxDbField >= config.minInternalField) {
            LOGEXIT("ERROR - Max Fields is too large %d", config.maxDbField);
        }
        config.fields[info->pos] = info;
        return info->pos;
    }

    LOGEXIT("ERROR - expr %s wasn't defined", exp);
}
/******************************************************************************/
int arkime_field_by_exp_ignore_error(const char *exp)
{
    ArkimeFieldInfo_t *info = 0;
    HASH_FIND(e_, fieldsByExp, exp, info);
    if (info) {
        if (info->pos != -1)
            return info->pos;

        // Need to change from field we just know about to real field
        if (strcmp(info->kind, "integer") == 0 || strcmp(info->kind, "seconds") == 0) {
            info->type = ARKIME_FIELD_TYPE_INT_HASH;
        } else if (strcmp(info->kind, "ip") == 0) {
            info->type = ARKIME_FIELD_TYPE_IP_GHASH;
        } else {
            info->type = ARKIME_FIELD_TYPE_STR_HASH;
        }
        info->pos = ARKIME_THREAD_INCROLD(config.maxDbField);
        if (config.maxDbField >= config.minInternalField) {
            LOGEXIT("ERROR - Max Fields is too large %d", config.maxDbField);
        }
        config.fields[info->pos] = info;
        return info->pos;
    }
    return -1;
}
/******************************************************************************/
LOCAL void arkime_field_truncated(ArkimeSession_t *session, const ArkimeFieldInfo_t *info)
{
    char str[1024];
    snprintf(str, sizeof(str), "truncated-field-%s", info->dbField);
    arkime_session_add_tag(session, str);
}

/******************************************************************************/
const char *arkime_field_string_add(int pos, ArkimeSession_t *session, const char *string, int len, gboolean copy)
{
    ArkimeField_t                    *field;
    ArkimeStringHashStd_t            *hash;
    ArkimeString_t                   *hstring;
    gboolean                          truncated = FALSE;

    if (pos < 0 || pos >= session->maxFields)
        return NULL;

    const ArkimeFieldInfo_t          *info = config.fields[pos];

    if (info->flags & ARKIME_FIELD_FLAG_DISABLED)
        return NULL;

    if (!session->fields[pos]) {
        field = ARKIME_TYPE_ALLOC(ArkimeField_t);
        session->fields[pos] = field;
        if (len < 0)
            len = strlen(string);

        if (len > ARKIME_FIELD_MAX_ELEMENT_SIZE) {
            len = ARKIME_FIELD_MAX_ELEMENT_SIZE;
            truncated = TRUE; // Tag once this field is set up, the tag could be going in this field
        }

        field->jsonSize = info->dbFieldLen;
        if (copy)
            string = g_strndup(string, len);
        switch (info->type) {
        case ARKIME_FIELD_TYPE_STR:
            field->str = (char *)string;
            goto added;
        case ARKIME_FIELD_TYPE_STR_ARRAY:
            field->sarray = g_ptr_array_new_with_free_func(g_free);
            g_ptr_array_add(field->sarray, (char *)string);
            goto added;
        case ARKIME_FIELD_TYPE_STR_HASH:
            // Not keyed, plugins look up s_hash in their own tables and the saved order must not be random
            hash = ARKIME_TYPE_ALLOC(ArkimeStringHashStd_t);
            HASH_INIT(s_, *hash, arkime_string_hash, arkime_string_ncmp);
            field->shash = hash;
            hstring = ARKIME_TYPE_ALLOC(ArkimeString_t);
            hstring->str = (char *)string;
            hstring->len = len;
            hstring->utf8 = 0;
            hstring->uw = 0;
            HASH_ADD_HASH(s_, *hash, arkime_string_hash_len(hstring->str, hstring->len), hstring->str, hstring);
            goto added;
        case ARKIME_FIELD_TYPE_STR_GHASH:
            field->ghash = g_hash_table_new_full(arkime_string_hash_keyed, g_str_equal, g_free, NULL);
            g_hash_table_add(field->ghash, (gpointer)string);
            goto added;
        default:
            LOGEXIT("ERROR - Not a string, expression: %s field: %s, tried to set '%.*s'", info->expression, info->dbFieldFull, len, string);
        }
    }

    if (len < 0)
        len = strlen(string);

    if (len > ARKIME_FIELD_MAX_ELEMENT_SIZE) {
        len = ARKIME_FIELD_MAX_ELEMENT_SIZE;
        arkime_field_truncated(session, info);
    }

    field = session->fields[pos];

    switch (info->type) {
    case ARKIME_FIELD_TYPE_STR:
        if (copy)
            string = g_strndup(string, len);
        g_free(field->str);
        field->str = (char *)string;
        goto added;
    case ARKIME_FIELD_TYPE_STR_ARRAY:
        if (info->flags & ARKIME_FIELD_FLAG_DIFF_FROM_LAST) {
            const char *last = g_ptr_array_index(field->sarray, field->sarray->len - 1);
            if (strncmp(last, string, len) == 0 && last[len] == 0) {
                return NULL;
            }
        }
        if (copy)
            string = g_strndup(string, len);
        g_ptr_array_add(field->sarray, (char *)string);
        goto added;
    case ARKIME_FIELD_TYPE_STR_HASH: {
        if (copy)
            string = g_strndup(string, len);

        uint32_t hhash = arkime_string_hash_len(string, len);
        HASH_FIND_HASH(s_, *(field->shash), hhash, string, hstring);

        if (hstring) {
            if (copy)
                g_free((gpointer)string);
            return NULL;
        }
        hstring = ARKIME_TYPE_ALLOC(ArkimeString_t);
        hstring->str = (char *)string;
        hstring->len = len;
        hstring->utf8 = 0;
        hstring->uw = 0;
        HASH_ADD_HASH(s_, *(field->shash), hhash, hstring->str, hstring);
        goto added;
    }
    case ARKIME_FIELD_TYPE_STR_GHASH:
        if (copy)
            string = g_strndup(string, len);
        if (g_hash_table_lookup(field->ghash, string)) {
            if (copy)
                g_free((gpointer)string);
            return NULL;
        }
        g_hash_table_add(field->ghash, (gpointer)string);
        goto added;
    default:
        LOGEXIT("ERROR - Not a string, expression: %s field: %s, tried to set '%.*s'", info->expression, info->dbFieldFull, len, string);
    }

added:
    JSON_SIZE_INCR(6 + 2 * len);
    if (truncated)
        arkime_field_truncated(session, info);
    if (info->ruleEnabled)
        arkime_rules_run_field_set(session, pos, (const gpointer) string);

    return string;
}
/******************************************************************************/
gboolean arkime_field_string_add_upper(int pos, ArkimeSession_t *session, const char *string, int len)
{
    if (pos < 0 || pos >= session->maxFields)
        return FALSE;

    if (len < 0)
        len = strlen(string);

    if (len > ARKIME_FIELD_MAX_ELEMENT_SIZE) {
        len = ARKIME_FIELD_MAX_ELEMENT_SIZE;
        arkime_field_truncated(session, config.fields[pos]);
    }

    char *upper = g_ascii_strup(string, len);
    if (!arkime_field_string_add(pos, session, upper, len, FALSE)) {
        g_free(upper);
        return FALSE;
    }
    return TRUE;
}
/******************************************************************************/
gboolean arkime_field_string_add_lower(int pos, ArkimeSession_t *session, const char *string, int len)
{
    if (pos < 0 || pos >= session->maxFields)
        return FALSE;

    if (len < 0)
        len = strlen(string);

    if (len > ARKIME_FIELD_MAX_ELEMENT_SIZE) {
        len = ARKIME_FIELD_MAX_ELEMENT_SIZE;
        arkime_field_truncated(session, config.fields[pos]);
    }

    char *lower = g_ascii_strdown(string, len);
    if (!arkime_field_string_add(pos, session, lower, len, FALSE)) {
        g_free(lower);
        return FALSE;
    }
    return TRUE;
}
/******************************************************************************/
gboolean arkime_field_string_add_host(int pos, ArkimeSession_t *session, char *string, int len)
{
    char *host;

    if (pos < 0 || pos >= session->maxFields)
        return FALSE;

    if (len < 0) {
        len = strlen(string);
    }

    if (len > ARKIME_FIELD_MAX_ELEMENT_SIZE) {
        len = ARKIME_FIELD_MAX_ELEMENT_SIZE;
        arkime_field_truncated(session, config.fields[pos]);
    }

    if (string[len] == 0)
        host = g_hostname_to_unicode(string);
    else {
        char ch = string[len];
        string[len] = 0;
        host = g_hostname_to_unicode(string);
        string[len] = ch;
    }
    if (!host || g_utf8_validate(host, -1, NULL) == 0) {
        if (len > 4 && arkime_memstr((const char *)string, len, "xn--", 4)) {
            arkime_session_add_tag(session, "bad-punycode");
        } else {
            arkime_session_add_tag(session, "bad-hostname");
        }
        if (host)
            g_free(host);
        return FALSE;
    }

    if (!arkime_field_string_add(pos, session, host, -1, FALSE)) {
        g_free(host);
        return FALSE;
    }
    return TRUE;
}
/******************************************************************************/
const char *arkime_field_string_uw_add(int pos, ArkimeSession_t *session, const char *string, int len, gpointer uw, gboolean copy)
{
    ArkimeField_t                    *field;
    ArkimeStringHashStd_t            *hash;
    ArkimeString_t                   *hstring;

    if (pos < 0 || pos >= session->maxFields)
        return NULL;

    const ArkimeFieldInfo_t          *info = config.fields[pos];

    if (info->flags & ARKIME_FIELD_FLAG_DISABLED)
        return NULL;

    if (!session->fields[pos]) {
        field = ARKIME_TYPE_ALLOC(ArkimeField_t);
        session->fields[pos] = field;
        if (len < 0)
            len = strlen(string);
        gboolean truncated = FALSE;
        if (len > ARKIME_FIELD_MAX_ELEMENT_SIZE) {
            len = ARKIME_FIELD_MAX_ELEMENT_SIZE;
            truncated = TRUE; // Tag once this field is set up, the tag could be going in this field
        }
        field->jsonSize = 6 + info->dbFieldLen + 2 * len;
        if (copy)
            string = g_strndup(string, len);
        switch (info->type) {
        case ARKIME_FIELD_TYPE_STR_HASH:
            hash = ARKIME_TYPE_ALLOC(ArkimeStringHashStd_t);
            HASH_INIT(s_, *hash, arkime_string_hash, arkime_string_ncmp);
            field->shash = hash;
            hstring = ARKIME_TYPE_ALLOC(ArkimeString_t);
            hstring->str = (char *)string;
            hstring->len = len;
            hstring->utf8 = 0;
            hstring->uw = uw;
            HASH_ADD_HASH(s_, *hash, arkime_string_hash_len(hstring->str, hstring->len), hstring->str, hstring);
            if (truncated)
                arkime_field_truncated(session, info);
            if (info->ruleEnabled)
                arkime_rules_run_field_set(session, pos, (const gpointer) string);
            return string;
        default:
            LOGEXIT("ERROR - Not a string hash, expression: %s field: %s, tried to set '%.*s'", info->expression, info->dbFieldFull, len, string);
        }
    }

    if (len < 0)
        len = strlen(string);

    if (len > ARKIME_FIELD_MAX_ELEMENT_SIZE) {
        len = ARKIME_FIELD_MAX_ELEMENT_SIZE;
        arkime_field_truncated(session, info);
    }

    field = session->fields[pos];

    switch (info->type) {
    case ARKIME_FIELD_TYPE_STR_HASH: {
        uint32_t hhash = arkime_string_hash_len(string, len);
        HASH_FIND_HASH(s_, *(field->shash), hhash, string, hstring);

        if (hstring) {
            return NULL;
        }

        hstring = ARKIME_TYPE_ALLOC(ArkimeString_t);
        if (copy)
            string = g_strndup(string, len);
        hstring->str = (char *)string;
        hstring->len = len;
        hstring->utf8 = 0;
        hstring->uw = uw;
        HASH_ADD_HASH(s_, *(field->shash), hhash, hstring->str, hstring);

        JSON_SIZE_INCR(6 + 2 * len);
        if (info->ruleEnabled)
            arkime_rules_run_field_set(session, pos, (const gpointer) string);
        return string;
    }
    default:
        LOGEXIT("ERROR - Not a string hash, expression: %s field: %s, tried to set '%.*s'", info->expression, info->dbFieldFull, len, string);
    }
}
/******************************************************************************/
gboolean arkime_field_int_add(int pos, ArkimeSession_t *session, int i)
{
    ArkimeField_t                    *field;
    ArkimeIntHashStd_t               *hash;
    ArkimeInt_t                      *hint;

    if (pos < 0 || pos >= session->maxFields)
        return FALSE;

    const ArkimeFieldInfo_t          *info = config.fields[pos];

    if (info->flags & ARKIME_FIELD_FLAG_DISABLED)
        return FALSE;

    if (!session->fields[pos]) {
        field = ARKIME_TYPE_ALLOC(ArkimeField_t);
        session->fields[pos] = field;
        field->jsonSize = info->dbFieldLen;
        switch (info->type) {
        case ARKIME_FIELD_TYPE_INT:
            field->i = i;
            goto added;
        case ARKIME_FIELD_TYPE_INT_ARRAY:
        case ARKIME_FIELD_TYPE_INT_ARRAY_UNIQUE:
            field->iarray = g_array_sized_new(FALSE, FALSE, sizeof(uint32_t), 2);
            g_array_append_val(field->iarray, i);
            goto added;
        case ARKIME_FIELD_TYPE_INT_HASH:
            hash = ARKIME_TYPE_ALLOC(ArkimeIntHashStd_t);
            HASH_INIT(i_, *hash, arkime_int_hash, arkime_int_cmp);
            field->ihash = hash;
            hint = ARKIME_TYPE_ALLOC(ArkimeInt_t);
            HASH_ADD(i_, *hash, (void *)(long)i, hint);
            goto added;
        case ARKIME_FIELD_TYPE_INT_GHASH:
            field->ghash = g_hash_table_new(NULL, NULL);
            g_hash_table_add(field->ghash, (void *)(long)i);
            goto added;
        default:
            LOGEXIT("ERROR - Not an integer, expression: %s field: %s, tried to set '%d'", info->expression, info->dbFieldFull, i);
        }
    }

    field = session->fields[pos];
    switch (info->type) {
    case ARKIME_FIELD_TYPE_INT:
        field->i = i;
        goto added;
    case ARKIME_FIELD_TYPE_INT_ARRAY_UNIQUE:
        for (guint j = 0; j < field->iarray->len; j++) {
            if (i == g_array_index(field->iarray, int32_t, j))
                return FALSE;
        }
        g_array_append_val(field->iarray, i);
        goto added;
    case ARKIME_FIELD_TYPE_INT_ARRAY:
        g_array_append_val(field->iarray, i);
        goto added;
    case ARKIME_FIELD_TYPE_INT_HASH:
        HASH_FIND_INT(i_, *(field->ihash), i, hint);
        if (hint) {
            return FALSE;
        }
        hint = ARKIME_TYPE_ALLOC(ArkimeInt_t);
        HASH_ADD(i_, *(field->ihash), (void *)(long)i, hint);
        goto added;
    case ARKIME_FIELD_TYPE_INT_GHASH:
        if (!g_hash_table_add(field->ghash, (void *)(long)i)) {
            return FALSE;
        }
        goto added;
    default:
        LOGEXIT("ERROR - Not an integer, expression: %s field: %s, tried to set '%d'", info->expression, info->dbFieldFull, i);
    }

added:
    JSON_SIZE_INCR(13);
    if (info->ruleEnabled)
        arkime_rules_run_field_set(session, pos, (gpointer)(long)i);

    return TRUE;
}
/******************************************************************************/
// Add to the total in an ARKIME_FIELD_TYPE_INT field, for counts several parsers of a session can have
gboolean arkime_field_int_sum(int pos, ArkimeSession_t *session, uint64_t i)
{
    if (pos < 0 || pos >= session->maxFields)
        return FALSE;

    if (session->fields[pos])
        i += session->fields[pos]->i;
    return arkime_field_int_add(pos, session, (int)MIN(i, 0x7fffffff));
}
/******************************************************************************/
gboolean arkime_field_float_add(int pos, ArkimeSession_t *session, float f)
{
    ArkimeField_t                    *field;
    uint32_t                          fint;

    if (pos < 0 || pos >= session->maxFields)
        return FALSE;

    // JSON has no nan or inf
    if (!isfinite(f))
        return FALSE;

    const ArkimeFieldInfo_t          *info = config.fields[pos];

    if (info->flags & ARKIME_FIELD_FLAG_DISABLED)
        return FALSE;

    if (!session->fields[pos]) {
        field = ARKIME_TYPE_ALLOC(ArkimeField_t);
        session->fields[pos] = field;
        field->jsonSize = info->dbFieldLen;
        switch (info->type) {
        case ARKIME_FIELD_TYPE_FLOAT:
            field->f = f;
            goto added;
        case ARKIME_FIELD_TYPE_FLOAT_ARRAY:
            field->farray = g_array_sized_new(FALSE, FALSE, sizeof(uint32_t), 2);
            g_array_append_val(field->farray, f);
            goto added;
        case ARKIME_FIELD_TYPE_FLOAT_GHASH:
            field->ghash = g_hash_table_new(NULL, NULL);
            memcpy(&fint, &f, 4);
            g_hash_table_add(field->ghash, (gpointer)(long)fint);
            goto added;
        default:
            LOGEXIT("ERROR - Not a float, expression: %s field: %s, tried to set '%f'", info->expression, info->dbFieldFull, f);
        }
    }

    field = session->fields[pos];
    switch (info->type) {
    case ARKIME_FIELD_TYPE_FLOAT:
        field->f = f;
        goto added;
    case ARKIME_FIELD_TYPE_FLOAT_ARRAY:
        g_array_append_val(field->farray, f);
        goto added;
    case ARKIME_FIELD_TYPE_FLOAT_GHASH:
        memcpy(&fint, &f, 4);
        if (!g_hash_table_add(field->ghash, (gpointer)(long)fint)) {
            return FALSE;
        }
        goto added;
    default:
        LOGEXIT("ERROR - Not a float, expression: %s field: %s, tried to set '%f'", info->expression, info->dbFieldFull, f);
    }

added:
    JSON_SIZE_INCR(15);
    if (info->ruleEnabled) {
        memcpy(&fint, &f, 4);
        arkime_rules_run_field_set(session, pos, (gpointer)(long)fint);
    }

    return TRUE;
}
/******************************************************************************/
gboolean arkime_field_ip_equal(gconstpointer v1, gconstpointer v2)
{
    return memcmp(v1, v2, 16) == 0;
}
/******************************************************************************/
SUPPRESS_UNSIGNED_INTEGER_OVERFLOW
guint arkime_field_ip_hash(gconstpointer v)
{
    const uint8_t *p;
    guint32 h = 5381;
    unsigned int i;

    for (i = 0, p = v; i < 16; i++, p++) {
        h = (h << 5) + h + *p;
    }

    return h;
}

/******************************************************************************/
void *arkime_field_parse_ip(const char *str)
{

    struct in6_addr *v = g_malloc(sizeof(struct in6_addr));

    if (strchr(str, '.')) {
        struct in_addr addr;
        if (inet_aton(str, &addr) == 0) {
            g_free(v);
            return NULL;
        }

        memset(v->s6_addr, 0, 8);
        ((uint32_t *)v->s6_addr)[2] = htonl(0xffff);
        ((uint32_t *)v->s6_addr)[3] = addr.s_addr;
    } else {
        if (inet_pton(AF_INET6, str, v) == 0) {
            g_free(v);
            return NULL;
        }
    }

    return v;
}
/******************************************************************************/
gboolean arkime_field_ip_add_str(int pos, ArkimeSession_t *session, const char *str)
{
    ArkimeField_t                    *field;

    if (pos < 0 || pos >= session->maxFields)
        return FALSE;

    const ArkimeFieldInfo_t          *info = config.fields[pos];

    if (info->flags & ARKIME_FIELD_FLAG_DISABLED)
        return FALSE;

    int len = strlen(str);
    struct in6_addr *v = arkime_field_parse_ip(str);

    if (!v) {
        return FALSE;
    }

    if (!session->fields[pos]) {
        field = ARKIME_TYPE_ALLOC(ArkimeField_t);
        session->fields[pos] = field;
        field->jsonSize = info->dbFieldLen;
        switch (info->type) {
        case ARKIME_FIELD_TYPE_IP:
            field->ip = v;
            goto added;
        case ARKIME_FIELD_TYPE_IP_GHASH:
            field->ghash = g_hash_table_new_full(arkime_field_ip_hash, arkime_field_ip_equal, g_free, NULL);
            g_hash_table_add(field->ghash, v);
            goto added;
        default:
            LOGEXIT("ERROR - Not an ip, expression: %s field: %s, tried to set '%s'", info->expression, info->dbFieldFull, str);
        }
    }

    field = session->fields[pos];
    switch (info->type) {
    case ARKIME_FIELD_TYPE_IP:
        g_free(field->ip);
        field->ip = v;
        goto added;
    case ARKIME_FIELD_TYPE_IP_GHASH:
        if (!g_hash_table_add(field->ghash, v)) {
            return FALSE;
        } else {
            goto added;
        }
    default:
        LOGEXIT("ERROR - Not an ip, expression: %s field: %s, tried to set '%s'", info->expression, info->dbFieldFull, str);
    }

added:
    JSON_SIZE_INCR(3 + len + 100);
    if (info->ruleEnabled)
        arkime_rules_run_field_set(session, pos, v);

    return TRUE;
}
/******************************************************************************/
gboolean arkime_field_ip4_add(int pos, ArkimeSession_t *session, uint32_t i)
{
    ArkimeField_t                    *field;
    char                              ipbuf[INET6_ADDRSTRLEN];

    if (pos < 0 || pos >= session->maxFields)
        return FALSE;

    const ArkimeFieldInfo_t          *info = config.fields[pos];

    if (info->flags & ARKIME_FIELD_FLAG_DISABLED)
        return FALSE;

    struct in6_addr *v = g_malloc(sizeof(struct in6_addr));

    memset(v->s6_addr, 0, 8);
    ((uint32_t *)v->s6_addr)[2] = htonl(0xffff);
    ((uint32_t *)v->s6_addr)[3] = i;

    if (!session->fields[pos]) {
        field = ARKIME_TYPE_ALLOC(ArkimeField_t);
        session->fields[pos] = field;
        field->jsonSize = info->dbFieldLen;
        switch (info->type) {
        case ARKIME_FIELD_TYPE_IP:
            field->ip = v;
            goto added;
        case ARKIME_FIELD_TYPE_IP_GHASH:
            field->ghash = g_hash_table_new_full(arkime_field_ip_hash, arkime_field_ip_equal, g_free, NULL);
            g_hash_table_add(field->ghash, v);
            goto added;
        default:
            arkime_ip4tostr(i, ipbuf, sizeof(ipbuf));
            LOGEXIT("ERROR - Not an ip, expression: %s field: %s, tried to set '%s'", info->expression, info->dbFieldFull, ipbuf);
        }
    }

    field = session->fields[pos];
    switch (info->type) {
    case ARKIME_FIELD_TYPE_IP:
        g_free(field->ip);
        field->ip = v;
        goto added;
    case ARKIME_FIELD_TYPE_IP_GHASH:
        if (!g_hash_table_add(field->ghash, v)) {
            return FALSE;
        } else {
            goto added;
        }
    default:
        arkime_ip4tostr(i, ipbuf, sizeof(ipbuf));
        LOGEXIT("ERROR - Not an ip, expression: %s field: %s, tried to set '%s'", info->expression, info->dbFieldFull, ipbuf);
    }

added:
    JSON_SIZE_INCR(3 + 15 + 100);
    if (info->ruleEnabled)
        arkime_rules_run_field_set(session, pos, v);

    return TRUE;
}
/******************************************************************************/
gboolean arkime_field_ip6_add(int pos, ArkimeSession_t *session, const uint8_t *val)
{
    ArkimeField_t                    *field;
    char                              ipbuf[INET6_ADDRSTRLEN];

    if (pos < 0 || pos >= session->maxFields)
        return FALSE;

    const ArkimeFieldInfo_t          *info = config.fields[pos];

    if (info->flags & ARKIME_FIELD_FLAG_DISABLED)
        return FALSE;

    struct in6_addr *v = g_memdup(val, sizeof(struct in6_addr));

    if (!session->fields[pos]) {
        field = ARKIME_TYPE_ALLOC(ArkimeField_t);
        session->fields[pos] = field;
        field->jsonSize = info->dbFieldLen;
        switch (info->type) {
        case ARKIME_FIELD_TYPE_IP:
            field->ip = v;
            goto added;
        case ARKIME_FIELD_TYPE_IP_GHASH:
            field->ghash = g_hash_table_new_full(arkime_field_ip_hash, arkime_field_ip_equal, g_free, NULL);
            g_hash_table_add(field->ghash, v);
            goto added;
        default:
            inet_ntop(AF_INET6, v, ipbuf, sizeof(ipbuf));
            LOGEXIT("ERROR - Not an ip, expression: %s field: %s, tried to set '%s'", info->expression, info->dbFieldFull, ipbuf);
        }
    }

    field = session->fields[pos];
    switch (info->type) {
    case ARKIME_FIELD_TYPE_IP:
        g_free(field->ip);
        field->ip = v;
        goto added;
    case ARKIME_FIELD_TYPE_IP_GHASH:
        if (!g_hash_table_add(field->ghash, v)) {
            return FALSE;
        } else {
            goto added;
        }
    default:
        inet_ntop(AF_INET6, v, ipbuf, sizeof(ipbuf));
        LOGEXIT("ERROR - Not an ip, expression: %s field: %s, tried to set '%s'", info->expression, info->dbFieldFull, ipbuf);
    }

added:
    JSON_SIZE_INCR(3 + 30 + 100);
    if (info->ruleEnabled)
        arkime_rules_run_field_set(session, pos, v);

    return TRUE;
}
/******************************************************************************/
void arkime_field_macoui_add(ArkimeSession_t *session, int macField, int ouiField, const uint8_t *mac)
{
    char str[20];

    arkime_sprint_hex_colon_string(str, mac, 6);

    if (arkime_field_string_add(macField, session, str, 17, TRUE))
        arkime_db_oui_lookup(ouiField, session, mac);
}
/******************************************************************************/
// Whether a mac field arkime_field_macoui_add fills already has the mac
gboolean arkime_field_mac_has(int pos, ArkimeSession_t *session, const uint8_t *mac)
{
    if (pos < 0 || pos >= session->maxFields || !session->fields[pos] || config.fields[pos]->type != ARKIME_FIELD_TYPE_STR_HASH)
        return FALSE;

    char str[20];
    arkime_sprint_hex_colon_string(str, mac, 6);

    ArkimeString_t *hstring;
    HASH_FIND_HASH(s_, *(session->fields[pos]->shash), arkime_string_hash_len(str, 17), str, hstring);
    return hstring != NULL;
}
/******************************************************************************/
// Whether an ip hash field already has the address, IPv4 is looked up v4 mapped like it is stored
gboolean arkime_field_ip_has(int pos, ArkimeSession_t *session, const struct in6_addr *ip)
{
    if (pos < 0 || pos >= session->maxFields || !session->fields[pos] || config.fields[pos]->type != ARKIME_FIELD_TYPE_IP_GHASH)
        return FALSE;

    return g_hash_table_contains(session->fields[pos]->ghash, ip);
}
/******************************************************************************/
void arkime_field_free(ArkimeSession_t *session)
{
    ArkimeString_t             *hstring;
    ArkimeStringHashStd_t      *shash;
    ArkimeInt_t                *hint;
    ArkimeIntHashStd_t         *ihash;
    ArkimeFieldObject_t        *ho;
    ArkimeFieldObjectHashStd_t *ohash;
    ArkimeFieldObjectFreeFunc   freeCB;

    for (int pos = 0; pos < session->maxFields; pos++) {
        ArkimeField_t        *field;

        if (!(field = session->fields[pos]))
            continue;

        switch (config.fields[pos]->type) {
        case ARKIME_FIELD_TYPE_STR:
            g_free(field->str);
            break;
        case ARKIME_FIELD_TYPE_STR_ARRAY:
            g_ptr_array_free(field->sarray, TRUE);
            break;
        case ARKIME_FIELD_TYPE_STR_HASH:
            shash = session->fields[pos]->shash;
            HASH_FORALL_POP_HEAD2(s_, *shash, hstring) {
                g_free(hstring->str);
                ARKIME_TYPE_FREE(ArkimeString_t, hstring);
            }
            ARKIME_TYPE_FREE(ArkimeStringHashStd_t, shash);
            break;
        case ARKIME_FIELD_TYPE_INT:
            break;
        case ARKIME_FIELD_TYPE_INT_ARRAY_UNIQUE:
        case ARKIME_FIELD_TYPE_INT_ARRAY:
            g_array_free(field->iarray, TRUE);
            break;
        case ARKIME_FIELD_TYPE_INT_HASH:
            ihash = session->fields[pos]->ihash;
            HASH_FORALL_POP_HEAD2(i_, *ihash, hint) {
                ARKIME_TYPE_FREE(ArkimeInt_t, hint);
            }
            ARKIME_TYPE_FREE(ArkimeIntHashStd_t, ihash);
            break;
        case ARKIME_FIELD_TYPE_FLOAT:
            break;
        case ARKIME_FIELD_TYPE_FLOAT_ARRAY:
            g_array_free(field->farray, TRUE);
            break;
        case ARKIME_FIELD_TYPE_IP:
            g_free(session->fields[pos]->ip);
            break;
        case ARKIME_FIELD_TYPE_IP_GHASH:
        case ARKIME_FIELD_TYPE_INT_GHASH:
        case ARKIME_FIELD_TYPE_STR_GHASH:
        case ARKIME_FIELD_TYPE_FLOAT_GHASH:
            g_hash_table_destroy(session->fields[pos]->ghash);
            break;
        case ARKIME_FIELD_TYPE_OBJECT: {
            freeCB = config.fields[pos]->object_free;
            ohash = session->fields[pos]->ohash;
            HASH_FORALL_POP_HEAD2(o_, *ohash, ho) {
                freeCB(ho);
            }
            ARKIME_TYPE_FREE(ArkimeFieldObjectHashStd_t, ohash);
        }
        break;
        } // switch
        ARKIME_TYPE_FREE(ArkimeField_t, session->fields[pos]);
    }
    ARKIME_SIZE_FREE("fields", session->fields);
    session->fields = 0;
}
/******************************************************************************/
void arkime_field_free_one(ArkimeSession_t *session, int pos)
{
    ArkimeString_t             *hstring;
    ArkimeStringHashStd_t      *shash;
    ArkimeInt_t                *hint;
    ArkimeIntHashStd_t         *ihash;
    ArkimeFieldObject_t        *ho;
    ArkimeFieldObjectHashStd_t *ohash;
    ArkimeFieldObjectFreeFunc   freeCB;
    ArkimeField_t              *field;

    if (pos < 0 || pos >= session->maxFields)
        return;
    if (!(field = session->fields[pos]))
        return;

    switch (config.fields[pos]->type) {
    case ARKIME_FIELD_TYPE_STR:
        g_free(field->str);
        break;
    case ARKIME_FIELD_TYPE_STR_ARRAY:
        g_ptr_array_free(field->sarray, TRUE);
        break;
    case ARKIME_FIELD_TYPE_STR_HASH:
        shash = field->shash;
        HASH_FORALL_POP_HEAD2(s_, *shash, hstring) {
            g_free(hstring->str);
            ARKIME_TYPE_FREE(ArkimeString_t, hstring);
        }
        ARKIME_TYPE_FREE(ArkimeStringHashStd_t, shash);
        break;
    case ARKIME_FIELD_TYPE_INT:
        break;
    case ARKIME_FIELD_TYPE_INT_ARRAY_UNIQUE:
    case ARKIME_FIELD_TYPE_INT_ARRAY:
        g_array_free(field->iarray, TRUE);
        break;
    case ARKIME_FIELD_TYPE_INT_HASH:
        ihash = field->ihash;
        HASH_FORALL_POP_HEAD2(i_, *ihash, hint) {
            ARKIME_TYPE_FREE(ArkimeInt_t, hint);
        }
        ARKIME_TYPE_FREE(ArkimeIntHashStd_t, ihash);
        break;
    case ARKIME_FIELD_TYPE_FLOAT:
        break;
    case ARKIME_FIELD_TYPE_FLOAT_ARRAY:
        g_array_free(field->farray, TRUE);
        break;
    case ARKIME_FIELD_TYPE_IP:
        g_free(field->ip);
        break;
    case ARKIME_FIELD_TYPE_IP_GHASH:
    case ARKIME_FIELD_TYPE_INT_GHASH:
    case ARKIME_FIELD_TYPE_STR_GHASH:
    case ARKIME_FIELD_TYPE_FLOAT_GHASH:
        g_hash_table_destroy(field->ghash);
        break;
    case ARKIME_FIELD_TYPE_OBJECT:
        freeCB = config.fields[pos]->object_free;
        ohash = field->ohash;
        HASH_FORALL_POP_HEAD2(o_, *ohash, ho) {
            freeCB(ho);
        }
        ARKIME_TYPE_FREE(ArkimeFieldObjectHashStd_t, ohash);
        break;
    }
    ARKIME_TYPE_FREE(ArkimeField_t, field);
    session->fields[pos] = NULL;
}
/******************************************************************************/
int arkime_field_object_register(const char *name, const char *help, ArkimeFieldObjectSaveFunc save, ArkimeFieldObjectFreeFunc free, ArkimeFieldObjectHashFunc hash, ArkimeFieldObjectCmpFunc cmp)
{
    int object_pos;
    ArkimeFieldInfo_t *object_info;

    object_pos = arkime_field_define(name, "notreal",
                                     name, name, name,
                                     help,
                                     ARKIME_FIELD_TYPE_OBJECT, ARKIME_FIELD_FLAG_CNT | ARKIME_FIELD_FLAG_NODB,
                                     (char *)NULL);

    // This should never be the case but better safe than sorry
    if (object_pos == -1) {
        LOGEXIT("ERROR - Field object position is %d", object_pos);
    }

    object_info = config.fields[object_pos];

    // This shouldn't happen but let's be sure
    if (!object_info) {
        LOGEXIT("ERROR - Field object info is null");
    }

    object_info->object_save = save;
    object_info->object_free = free;
    object_info->object_hash = hash;
    object_info->object_cmp = cmp;

    return object_info->pos;
}
/******************************************************************************/
gboolean arkime_field_object_add(int pos, ArkimeSession_t *session, ArkimeFieldObject_t *object, int len)
{
    ArkimeField_t               *field;
    ArkimeFieldObjectHashStd_t  *hash;
    ArkimeFieldObject_t         *ho;

    if (pos < 0 || pos >= session->maxFields)
        return FALSE;

    const ArkimeFieldInfo_t     *info = config.fields[pos];

    if (info->flags & ARKIME_FIELD_FLAG_DISABLED)
        return FALSE;

    if (!session->fields[pos]) {
        field = ARKIME_TYPE_ALLOC(ArkimeField_t);
        session->fields[pos] = field;
        // 3 for the quotes and colon
        // length of the object name
        // 4 for the brackets and braces
        // len should be the length of the contents of the object
        field->jsonSize = 3 + info->dbFieldLen + 4 + len;
        switch (info->type) {
        case ARKIME_FIELD_TYPE_OBJECT:
            hash = ARKIME_TYPE_ALLOC(ArkimeFieldObjectHashStd_t);
            HASH_INIT(o_, *hash, info->object_hash, info->object_cmp);
            field->ohash = hash;
            HASH_ADD(o_, *hash, object->object, object);
            return TRUE;
        default:
            LOGEXIT("ERROR - Not a field object %s field", info->dbField);
        }
    }

    field = session->fields[pos];
    switch (info->type) {
    case ARKIME_FIELD_TYPE_OBJECT:
        HASH_FIND(o_, *(field->ohash), object->object, ho);
        // A duplicate isn't stored, so it adds nothing to the record, the caller frees it
        if (ho)
            return FALSE;
        // 3 for braces and comma
        // len should be the length of contents of the object
        field->jsonSize += 3 + len;
        HASH_ADD(o_, *(field->ohash), object->object, object);
        return TRUE;
    default:
        LOGEXIT("ERROR - Not a field object %s field", info->dbField);
    }
}

/******************************************************************************/
int arkime_field_count(int pos, ArkimeSession_t *session)
{
    ArkimeField_t         *field;

    if (pos < 0 || pos >= session->maxFields)
        return 0;

    if (!session->fields[pos])
        return 0;

    field = session->fields[pos];

    switch (config.fields[pos]->type) {
    case ARKIME_FIELD_TYPE_INT:
    case ARKIME_FIELD_TYPE_STR:
    case ARKIME_FIELD_TYPE_IP:
        return 1;
    case ARKIME_FIELD_TYPE_STR_ARRAY:
        return field->sarray->len;
    case ARKIME_FIELD_TYPE_INT_ARRAY:
        return field->iarray->len;
    case ARKIME_FIELD_TYPE_STR_HASH:
        return HASH_COUNT(s_, *(field->shash));
    case ARKIME_FIELD_TYPE_INT_HASH:
        return HASH_COUNT(i_, *(field->ihash));
    case ARKIME_FIELD_TYPE_IP_GHASH:
    case ARKIME_FIELD_TYPE_INT_GHASH:
    case ARKIME_FIELD_TYPE_STR_GHASH:
        return g_hash_table_size(field->ghash);
    case ARKIME_FIELD_TYPE_OBJECT:
        return HASH_COUNT(o_, *(field->ohash));
    default:
        LOGEXIT("ERROR - Unknown field type for counting %s %d", config.fields[pos]->dbField, config.fields[pos]->type);
    }
}
/******************************************************************************/
void arkime_field_swap(int pos1, int pos2, ArkimeSession_t *session)
{
    if (pos1 < 0 || pos2 < 0 || pos1 >= session->maxFields || pos2 >= session->maxFields)
        return;

    ArkimeField_t *field = session->fields[pos1];
    session->fields[pos1] = session->fields[pos2];
    session->fields[pos2] = field;

    // jsonSize includes the db field name, which can differ in length across the pair
    const int diff = (int)config.fields[pos1]->dbFieldLen - (int)config.fields[pos2]->dbFieldLen;
    if (session->fields[pos1])
        session->fields[pos1]->jsonSize += diff;
    if (session->fields[pos2])
        session->fields[pos2]->jsonSize -= diff;
}
/******************************************************************************/
LOCAL int arkime_field_ops_should_run_int_op(const ArkimeFieldOp_t *op, int value)
{
    switch (op->set) {
    case ARKIME_FIELD_OP_SET:
        if (op->strLenOrInt == value)
            return 0; // Don't run since value is the same
        return 1;
    case ARKIME_FIELD_OP_SET_IF_MORE:
        if (op->strLenOrInt > value)
            return 1;
        return 0;
    case ARKIME_FIELD_OP_SET_IF_LESS:
        if (op->strLenOrInt < value)
            return 1;
        return 0;
    }
    return 0;
}
/******************************************************************************/
LOCAL void arkime_field_ops_run_match_special(ArkimeSession_t *session, ArkimeFieldOps_t *ops, int matchPos, gboolean special)
{
    for (int i = 0; i < ops->num; i++) {
        const ArkimeFieldOp_t *op = &(ops->ops[i]);
        int16_t fieldPos = op->fieldPos;

        // Special field pos that really are setting a field in sessions
        if (fieldPos < 0) {
            if (!special)
                continue;
            switch (fieldPos) {
            case ARKIME_FIELD_SPECIAL_STOP_SPI:
                if (arkime_field_ops_should_run_int_op(op, session->stopSPI))
                    arkime_session_set_stop_spi(session, op->strLenOrInt);
                break;
            case ARKIME_FIELD_SPECIAL_STOP_PCAP:
                if (op->set == ARKIME_FIELD_OP_SET_FROM_NOW) {
                    // Only lowers the limit, packet.c adds truncated-pcap when a packet isn't saved
                    const uint32_t value = session->packets[0] + session->packets[1] + op->strLenOrInt;
                    if (value < session->stopSaving)
                        session->stopSaving = value;
                } else if (arkime_field_ops_should_run_int_op(op, session->stopSaving)) {
                    session->stopSaving = op->strLenOrInt;
                    if (session->packets[0] + session->packets[1] >= session->stopSaving)
                        arkime_session_add_tag(session, "truncated-pcap");
                }
                break;
            case ARKIME_FIELD_SPECIAL_MIN_SAVE:
                if (arkime_field_ops_should_run_int_op(op, session->minSaving)) {
                    session->minSaving = op->strLenOrInt;
                }
                break;
            case ARKIME_FIELD_SPECIAL_DROP_SRC:
                arkime_packet_drophash_add(session, 0, op->strLenOrInt);
                break;
            case ARKIME_FIELD_SPECIAL_DROP_DST:
                arkime_packet_drophash_add(session, 1, op->strLenOrInt);
                break;
            case ARKIME_FIELD_SPECIAL_DROP_SESSION:
                arkime_packet_drophash_add(session, -1, op->strLenOrInt);
                break;
            case ARKIME_FIELD_SPECIAL_STOP_YARA:
                if (arkime_field_ops_should_run_int_op(op, session->stopYara)) {
                    session->stopYara = op->strLenOrInt;
                }
                break;
            case ARKIME_FIELD_SPECIAL_CLOSE_NOW:
                arkime_session_mark_for_close(session);
                break;
            case ARKIME_FIELD_SPECIAL_FLIP_SRC_DST:
                arkime_session_flip_src_dst(session);
                break;
            case ARKIME_FIELD_SPECIAL_MAX_PACKETS:
                if (arkime_field_ops_should_run_int_op(op, session->maxPackets)) {
                    session->maxPackets = op->strLenOrInt;
                }
                break;
            }
            continue;
        }

        // If matchPos isn't -1 then we are doing a match and we need to remap the fieldPos
        if (matchPos >= 0 && fieldOpsRemap[fieldPos][matchPos] >= 0) {
            fieldPos = fieldOpsRemap[fieldPos][matchPos];
        }

        // Internal Fields
        if (fieldPos >= config.minInternalField) {
            LOG("WARNING - not allowed to set %s", config.fields[fieldPos]->expression);
            continue;
        }

        switch (config.fields[fieldPos]->type) {
        case ARKIME_FIELD_TYPE_INT:
            if (arkime_field_count(fieldPos, session) == 0 ||
                arkime_field_ops_should_run_int_op(op, session->fields[fieldPos]->i)) {

                arkime_field_int_add(fieldPos, session, op->strLenOrInt);
            }
            break;
        case ARKIME_FIELD_TYPE_INT_HASH:
        case ARKIME_FIELD_TYPE_INT_GHASH:
        case ARKIME_FIELD_TYPE_INT_ARRAY:
        case ARKIME_FIELD_TYPE_INT_ARRAY_UNIQUE:
            arkime_field_int_add(fieldPos, session, op->strLenOrInt);
            break;
        case ARKIME_FIELD_TYPE_FLOAT_GHASH:
        case ARKIME_FIELD_TYPE_FLOAT:
        case ARKIME_FIELD_TYPE_FLOAT_ARRAY:
            arkime_field_float_add(fieldPos, session, op->f);
            break;
        case ARKIME_FIELD_TYPE_IP:
        case ARKIME_FIELD_TYPE_IP_GHASH:
            arkime_field_ip_add_str(fieldPos, session, op->str);
            break;
        case ARKIME_FIELD_TYPE_STR:
        case ARKIME_FIELD_TYPE_STR_ARRAY:
        case ARKIME_FIELD_TYPE_STR_HASH:
        case ARKIME_FIELD_TYPE_STR_GHASH:
            arkime_field_string_add(fieldPos, session, op->str, op->strLenOrInt, TRUE);
            break;
        case ARKIME_FIELD_TYPE_OBJECT:
            // Unsupported
            break;
        }
    }
}
/******************************************************************************/
void arkime_field_ops_run_match(ArkimeSession_t *session, ArkimeFieldOps_t *ops, int matchPos)
{
    arkime_field_ops_run_match_special(session, ops, matchPos, TRUE);
}
/******************************************************************************/
/* The match was on a value the traffic claims, like an X-Forwarded-For ip or
 * an ip used as a Host, so only the tags and fields are added. The special
 * ops, like _dontSaveSPI or _dropByDst, would let anyone who names a listed
 * value change how their own session, or others, are saved.
 */
void arkime_field_ops_run_match_claimed(ArkimeSession_t *session, ArkimeFieldOps_t *ops, int matchPos)
{
    arkime_field_ops_run_match_special(session, ops, matchPos, FALSE);
}
/******************************************************************************/
void arkime_field_ops_run(ArkimeSession_t *session, ArkimeFieldOps_t *ops)
{
    arkime_field_ops_run_match(session, ops, -1);
}
/******************************************************************************/
void arkime_field_ops_free(ArkimeFieldOps_t *ops)
{
    if (ops->flags & ARKIME_FIELD_OPS_FLAGS_COPY) {
        for (int i = 0; i < ops->num; i++) {
            g_free(ops->ops[i].str);
        }
    }
    if (ops->ops)
        ARKIME_SIZE_FREE("ops", ops->ops);
    ops->ops = NULL;
    ops->size = 0;
    ops->num = 0;
}
/******************************************************************************/
char *arkime_field_ops_parse(ArkimeFieldOps_t *ops, uint16_t flags, gchar **strs)
{
    char error[1000];
    int  i;

    for (i = 0; strs[i]; i++) { }
    arkime_field_ops_init(ops, i, flags);

    for (i = 0; strs[i]; i++) {
        char *equal = strchr(strs[i], '=');
        if (!equal) {
            snprintf(error, sizeof(error), "Must be FieldExpr=value, missing equal '%s'", strs[i]);
            return g_strdup(error);
        }
        int len = strlen(equal + 1);
        if (!len) {
            snprintf(error, sizeof(error), "Must be FieldExpr=value, empty value for '%s'", strs[i]);
            return g_strdup(error);
        }
        *equal = 0;
        int fieldPos = arkime_field_by_exp_ignore_error(strs[i]);
        if (fieldPos == -1) {
            snprintf(error, sizeof(error), "Must be FieldExpr=value, Unknown field expression '%s'", strs[i]);
            return g_strdup(error);
        }
        arkime_field_ops_add(ops, fieldPos, equal + 1, len);
    }
    return NULL;
}
/******************************************************************************/
void arkime_field_ops_init(ArkimeFieldOps_t *ops, int numOps, uint16_t flags)
{
    ops->num   = 0;
    ops->size  = numOps;
    ops->flags = flags;

    if (numOps > 0)
        ops->ops = ARKIME_SIZE_ALLOC("ops", numOps * sizeof(ArkimeFieldOp_t));
    else
        ops->ops = NULL;
}


/******************************************************************************/
LOCAL void arkime_field_ops_int_parse(ArkimeFieldOp_t *op, const char *value)
{
    int len;
    switch (value[0]) {
    case '<':
        op->set = ARKIME_FIELD_OP_SET_IF_LESS;
        op->strLenOrInt = atoi(value + 1);
        break;
    case '>':
        op->set = ARKIME_FIELD_OP_SET_IF_MORE;
        op->strLenOrInt = atoi(value + 1);
        break;
    case '=':
        op->set = ARKIME_FIELD_OP_SET;
        op->strLenOrInt = atoi(value + 1);
        break;
    case 'm':
        len = strlen(value);
        if (len < 5) {
            op->set = ARKIME_FIELD_OP_SET;
            op->strLenOrInt = 0;
        } else if (strncmp(value, "min ", 4) == 0) {
            op->set = ARKIME_FIELD_OP_SET_IF_LESS;
            op->strLenOrInt = atoi(value + 4);
        } else if (strncmp(value, "max ", 4) == 0) {
            op->set = ARKIME_FIELD_OP_SET_IF_MORE;
            op->strLenOrInt = atoi(value + 4);
        } else {
            op->set = ARKIME_FIELD_OP_SET;
            op->strLenOrInt = 0;
        }
        break;
    default:
        op->set = ARKIME_FIELD_OP_SET;
        op->strLenOrInt = atoi(value);
        break;
    }
}
/******************************************************************************/
void arkime_field_ops_add_match(ArkimeFieldOps_t *ops, int fieldPos, char *value, int valuelen, int matchPos)
{
    if (ops->num >= ops->size) {
        ops->size = ops->size == 0 ? 1 : ceil(ops->size * 1.6);
        ARKIME_SIZE_REALLOC("ops", ops->ops, ops->size * sizeof(ArkimeFieldOp_t));
    }

    if (fieldPos == -1 || fieldPos >= config.maxDbField) {
        LOG("WARNING - Not adding %d %s %d", fieldPos, value, valuelen);
        return;
    }

    ArkimeFieldOp_t *op = &(ops->ops[ops->num]);

    op->fieldPos = fieldPos;
    op->matchPos = matchPos;

    if (fieldPos < 0) {
        switch (op->fieldPos) {
        case ARKIME_FIELD_SPECIAL_STOP_SPI:
            arkime_field_ops_int_parse(op, value);
            if (op->strLenOrInt > 1) op->strLenOrInt = 1;
            if (op->strLenOrInt < 0) op->strLenOrInt = 0;
            op->str = 0;
            break;
        case ARKIME_FIELD_SPECIAL_STOP_PCAP:
            if (value[0] == '+') {
                op->set = ARKIME_FIELD_OP_SET_FROM_NOW;
                op->strLenOrInt = atoi(value + 1);
            } else {
                arkime_field_ops_int_parse(op, value);
            }
            if (op->strLenOrInt > 0xffff) op->strLenOrInt = 0xffff;
            if (op->strLenOrInt < 0) op->strLenOrInt = 0;
            op->str = 0;
            break;
        case ARKIME_FIELD_SPECIAL_MIN_SAVE:
            arkime_field_ops_int_parse(op, value);
            if (op->strLenOrInt > 0xff) op->strLenOrInt = 0xff;
            if (op->strLenOrInt < 0) op->strLenOrInt = 0;
            op->str = 0;
            break;
        case ARKIME_FIELD_SPECIAL_DROP_SRC:
        case ARKIME_FIELD_SPECIAL_DROP_DST:
        case ARKIME_FIELD_SPECIAL_DROP_SESSION:
            op->strLenOrInt = atoi(value);
            if (op->strLenOrInt < 0) op->strLenOrInt = 0;
            op->str = 0;
            break;
        case ARKIME_FIELD_SPECIAL_STOP_YARA:
            arkime_field_ops_int_parse(op, value);
            if (op->strLenOrInt > 1) op->strLenOrInt = 1;
            if (op->strLenOrInt < 0) op->strLenOrInt = 0;
            op->str = 0;
            break;
        case ARKIME_FIELD_SPECIAL_CLOSE_NOW:
        case ARKIME_FIELD_SPECIAL_FLIP_SRC_DST:
            op->strLenOrInt = 1;
            op->str = 0; // ops array isn't zeroed, arkime_field_ops_free frees str
            break;
        case ARKIME_FIELD_SPECIAL_MAX_PACKETS:
            arkime_field_ops_int_parse(op, value);
            if (op->strLenOrInt > 0xffff) op->strLenOrInt = 0xffff;
            if (op->strLenOrInt < 1) op->strLenOrInt = 1;
            op->str = 0;
            break;
        default:
            LOG("WARNING - Unknown special field pos %d", fieldPos);
            break;
        }
    } else {
        if (fieldPos >= config.minInternalField && !config.fields[fieldPos]->setCb) {
            LOG("WARNING - not allowed to set %s", config.fields[fieldPos]->expression);
            return;
        }

        switch (config.fields[fieldPos]->type) {
        case  ARKIME_FIELD_TYPE_INT:
            op->str = 0;
            arkime_field_ops_int_parse(op, value);
            break;
        case  ARKIME_FIELD_TYPE_INT_HASH:
        case  ARKIME_FIELD_TYPE_INT_GHASH:
        case  ARKIME_FIELD_TYPE_INT_ARRAY:
            op->str = 0;
            op->strLenOrInt = atoi(value);
            break;
        case  ARKIME_FIELD_TYPE_FLOAT_GHASH:
        case  ARKIME_FIELD_TYPE_FLOAT:
        case  ARKIME_FIELD_TYPE_FLOAT_ARRAY:
            op->str = 0;
            op->f = atof(value);
            if (!isfinite(op->f)) {
                LOG_RATE(60, "WARNING - Ignoring value '%s' for %s, not a number that can be saved", value, config.fields[fieldPos]->expression);
                return;
            }
            break;
        case  ARKIME_FIELD_TYPE_STR:
        case  ARKIME_FIELD_TYPE_STR_ARRAY:
        case  ARKIME_FIELD_TYPE_STR_HASH:
        case  ARKIME_FIELD_TYPE_STR_GHASH:
        case  ARKIME_FIELD_TYPE_IP:
        case  ARKIME_FIELD_TYPE_IP_GHASH:
            if (valuelen == -1)
                valuelen = strlen(value);
            op->strLenOrInt = valuelen;
            if (ops->flags & ARKIME_FIELD_OPS_FLAGS_COPY) {
                // g_utf8_* can read past the end of invalid utf8
                gboolean utf8 = (config.fields[fieldPos]->flags & ARKIME_FIELD_FLAG_FORCE_UTF8) && g_utf8_validate(value, valuelen, NULL);
                switch (config.fields[fieldPos]->strKind) {
                case ARKIME_FIELD_STRKIND_NORMAL:
                    op->str = g_strndup(value, valuelen);
                    break;
                case ARKIME_FIELD_STRKIND_LOWER:
                    op->str = utf8 ? g_utf8_strdown(value, valuelen) : g_ascii_strdown(value, valuelen);
                    op->strLenOrInt = strlen(op->str);
                    break;
                case ARKIME_FIELD_STRKIND_UPPER:
                    op->str = utf8 ? g_utf8_strup(value, valuelen) : g_ascii_strup(value, valuelen);
                    op->strLenOrInt = strlen(op->str);
                    break;
                }
            } else
                op->str = value;
            break;
        default:
            LOG("WARNING - Unsupported expression type %d for %s", config.fields[fieldPos]->type, value);
            return;
        }
    }
    ops->num++;
}
/******************************************************************************/
void arkime_field_ops_add(ArkimeFieldOps_t *ops, int fieldPos, char *value, int valuelen)
{
    arkime_field_ops_add_match(ops, fieldPos, value, valuelen, -1);
}
/******************************************************************************/
// Parse oldExpr=matchExpr1=newExpr1;matchExpr2=newExpr2
LOCAL gboolean arkime_field_load_field_remap(gpointer UNUSED(user_data))
{
    gsize keys_len;

    gchar **keys = arkime_config_section_keys(NULL, "custom-fields-remap", &keys_len);

    if (!keys)
        return G_SOURCE_REMOVE;

    for (int i = 0; i < (int)keys_len; i++) {
        int oldPos = arkime_field_by_exp_ignore_error(keys[i]);
        if (oldPos == -1) {
            LOG("WARNING - Unknown field '%s', not remapping", keys[i]);
            continue;
        }
        gchar *info = arkime_config_section_str(NULL, "custom-fields-remap", keys[i], NULL);
        if (!info)
            CONFIGEXIT("Invalid value for '%s' in section [custom-fields-remap]", keys[i]);

        char **kvs = g_strsplit(info, ";", 0);
        for (int k = 0; kvs[k]; k++) {
            char *key = kvs[k];
            char *value = strchr(key, '=');
            if (!value)
                continue;
            *value = 0;
            value++;
            while (isspace((uint8_t) *key)) key++;
            g_strchomp(key);
            while (isspace((uint8_t) *value)) value++;
            g_strchomp(value);
            int matchPos = arkime_field_by_exp_ignore_error(key);
            if (matchPos == -1) {
                LOG("WARNING - Unknown field '%s', not remapping", key);
                continue;
            }
            int newPos = arkime_field_by_exp_ignore_error(value);
            if (newPos == -1) {
                LOG("WARNING - Unknown field '%s', not remapping", value);
                continue;
            }
            fieldOpsRemap[oldPos][matchPos] = newPos;
        }
        g_strfreev(kvs);
        g_free(info);
    }
    g_strfreev(keys);
    return G_SOURCE_REMOVE;
}
/******************************************************************************/
LOCAL void *arkime_field_getcb_src_ip(const ArkimeSession_t *session, int UNUSED(pos))
{
    return (void *)&session->addr1;
}
/******************************************************************************/
LOCAL void *arkime_field_getcb_src_port(const ArkimeSession_t *session, int UNUSED(pos))
{
    return (void *)(long)session->port1;
}
/******************************************************************************/
LOCAL void *arkime_field_getcb_dst_ip(const ArkimeSession_t *session, int UNUSED(pos))
{
    return (void *)&session->addr2;
}
/******************************************************************************/
LOCAL void *arkime_field_getcb_dst_port(const ArkimeSession_t *session, int UNUSED(pos))
{
    return (void *)(long)session->port2;
}
/******************************************************************************/
LOCAL void *arkime_field_getcb_tcpflags_syn(const ArkimeSession_t *session, int UNUSED(pos))
{
    return (void *)(long)session->tcpData.tcpFlagCnt[ARKIME_TCPFLAG_SYN];
}
/******************************************************************************/
LOCAL void *arkime_field_getcb_tcpflags_syn_ack(const ArkimeSession_t *session, int UNUSED(pos))
{
    return (void *)(long)session->tcpData.tcpFlagCnt[ARKIME_TCPFLAG_SYN_ACK];
}
/******************************************************************************/
LOCAL void *arkime_field_getcb_tcpflags_ack(const ArkimeSession_t *session, int UNUSED(pos))
{
    return (void *)(long)session->tcpData.tcpFlagCnt[ARKIME_TCPFLAG_ACK];
}
/******************************************************************************/
LOCAL void *arkime_field_getcb_tcpflags_psh(const ArkimeSession_t *session, int UNUSED(pos))
{
    return (void *)(long)session->tcpData.tcpFlagCnt[ARKIME_TCPFLAG_PSH];
}
/******************************************************************************/
LOCAL void *arkime_field_getcb_tcpflags_rst(const ArkimeSession_t *session, int UNUSED(pos))
{
    return (void *)(long)session->tcpData.tcpFlagCnt[ARKIME_TCPFLAG_RST];
}
/******************************************************************************/
LOCAL void *arkime_field_getcb_tcpflags_fin(const ArkimeSession_t *session, int UNUSED(pos))
{
    return (void *)(long)session->tcpData.tcpFlagCnt[ARKIME_TCPFLAG_FIN];
}
/******************************************************************************/
LOCAL void *arkime_field_getcb_tcpflags_urg(const ArkimeSession_t *session, int UNUSED(pos))
{
    return (void *)(long)session->tcpData.tcpFlagCnt[ARKIME_TCPFLAG_URG];
}
/******************************************************************************/
LOCAL void *arkime_field_getcb_tcpflags_ece(const ArkimeSession_t *session, int UNUSED(pos))
{
    return (void *)(long)session->tcpData.tcpFlagCnt[ARKIME_TCPFLAG_ECE];
}
/******************************************************************************/
LOCAL void *arkime_field_getcb_tcpflags_cwr(const ArkimeSession_t *session, int UNUSED(pos))
{
    return (void *)(long)session->tcpData.tcpFlagCnt[ARKIME_TCPFLAG_CWR];
}
/******************************************************************************/
LOCAL void *arkime_field_getcb_tcpflags_ae(const ArkimeSession_t *session, int UNUSED(pos))
{
    return (void *)(long)session->tcpData.tcpFlagCnt[ARKIME_TCPFLAG_AE];
}
/******************************************************************************/
LOCAL void *arkime_field_getcb_tcpflags_srcZero(const ArkimeSession_t *session, int UNUSED(pos))
{
    return (void *)(long)session->tcpData.tcpFlagCnt[ARKIME_TCPFLAG_SRC_ZERO];
}
/******************************************************************************/
LOCAL void *arkime_field_getcb_tcpflags_dstZero(const ArkimeSession_t *session, int UNUSED(pos))
{
    return (void *)(long)session->tcpData.tcpFlagCnt[ARKIME_TCPFLAG_DST_ZERO];
}
/******************************************************************************/
LOCAL void *arkime_field_getcb_tcp_synSet(const ArkimeSession_t *session, int UNUSED(pos))
{
    return (void *)(long)session->synSet;
}
/******************************************************************************/
LOCAL void *arkime_field_getcb_packets_src(const ArkimeSession_t *session, int UNUSED(pos))
{
    return (void *)(long)session->packets[0];
}
/******************************************************************************/
LOCAL void *arkime_field_getcb_packets_dst(const ArkimeSession_t *session, int UNUSED(pos))
{
    return (void *)(long)session->packets[1];
}
/******************************************************************************/
LOCAL void *arkime_field_getcb_databytes_src(const ArkimeSession_t *session, int UNUSED(pos))
{
    return (void *)(long)session->databytes[0];
}
/******************************************************************************/
LOCAL void *arkime_field_getcb_databytes_dst(const ArkimeSession_t *session, int UNUSED(pos))
{
    return (void *)(long)session->databytes[1];
}
/******************************************************************************/
LOCAL void *arkime_field_getcb_community_id(const ArkimeSession_t *session, int UNUSED(pos))
{

    const uint32_t mflags = mProtocols[session->mProtocol].flags;
    char *communityId;
    if (mflags & ARKIME_MPROTOCOL_FLAG_COMMUNITYID_ICMP) {
        communityId = arkime_db_community_id_icmp(session);
    } else if (mflags & ARKIME_MPROTOCOL_FLAG_COMMUNITYID) {
        communityId = arkime_db_community_id(session);
    } else {
        return NULL;
    }
    arkime_free_later(communityId, g_free);

    return communityId;
}
/******************************************************************************/
LOCAL void *arkime_field_getcb_dst_ip_port(const ArkimeSession_t *session, int UNUSED(pos))
{
    char *ipstr = g_malloc(INET6_ADDRSTRLEN + 10);

    if (ARKIME_SESSION_IS_v4(session)) {
        char *end = arkime_ip4tostr(ARKIME_V6_TO_V4(session->addr2), ipstr, INET6_ADDRSTRLEN);
        snprintf(end, 10, ":%d", session->port2);
    } else {
        inet_ntop(AF_INET6, &session->addr2, ipstr, INET6_ADDRSTRLEN);
        int len = strlen(ipstr);
        snprintf(ipstr + len, 10, ".%d", session->port2);
    }

    arkime_free_later(ipstr, g_free);

    return ipstr;
}
/******************************************************************************/
void arkime_field_init()
{
    config.maxDbField = 0;
    config.minInternalField = ARKIME_FIELDS_MAX;
    HASH_INIT(d_, fieldsByDb, arkime_string_hash, arkime_string_cmp);
    HASH_INIT(e_, fieldsByExp, arkime_string_hash, (HASH_CMP_FUNC)arkime_field_exp_cmp);
    groupName2Num = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, NULL);

    arkime_field_by_exp_add_special("dontSaveSPI", ARKIME_FIELD_SPECIAL_STOP_SPI);
    arkime_field_by_exp_add_special("_dontSaveSPI", ARKIME_FIELD_SPECIAL_STOP_SPI);
    arkime_field_by_exp_add_special("_maxPacketsToSave", ARKIME_FIELD_SPECIAL_STOP_PCAP);
    arkime_field_by_exp_add_special("_minPacketsBeforeSavingSPI", ARKIME_FIELD_SPECIAL_MIN_SAVE);
    arkime_field_by_exp_add_special("_dropBySrc", ARKIME_FIELD_SPECIAL_DROP_SRC);
    arkime_field_by_exp_add_special("_dropByDst", ARKIME_FIELD_SPECIAL_DROP_DST);
    arkime_field_by_exp_add_special("_dropBySession", ARKIME_FIELD_SPECIAL_DROP_SESSION);
    arkime_field_by_exp_add_special("_dontCheckYara", ARKIME_FIELD_SPECIAL_STOP_YARA);
    arkime_field_by_exp_add_special("_closeNow", ARKIME_FIELD_SPECIAL_CLOSE_NOW);
    arkime_field_by_exp_add_special("_flipSrcDst", ARKIME_FIELD_SPECIAL_FLIP_SRC_DST);
    arkime_field_by_exp_add_special("_maxPackets", ARKIME_FIELD_SPECIAL_MAX_PACKETS);

    arkime_field_by_exp_add_internal("ip.src", ARKIME_FIELD_TYPE_IP, arkime_field_getcb_src_ip, NULL);
    arkime_field_by_exp_add_internal("port.src", ARKIME_FIELD_TYPE_INT, arkime_field_getcb_src_port, NULL);
    arkime_field_by_exp_add_internal("ip.dst", ARKIME_FIELD_TYPE_IP, arkime_field_getcb_dst_ip, NULL);
    arkime_field_by_exp_add_internal("port.dst", ARKIME_FIELD_TYPE_INT, arkime_field_getcb_dst_port, NULL);

    arkime_field_by_exp_add_internal("tcpflags.syn", ARKIME_FIELD_TYPE_INT, arkime_field_getcb_tcpflags_syn, NULL);
    arkime_field_by_exp_add_internal("tcpflags.syn-ack", ARKIME_FIELD_TYPE_INT, arkime_field_getcb_tcpflags_syn_ack, NULL);
    arkime_field_by_exp_add_internal("tcpflags.ack", ARKIME_FIELD_TYPE_INT, arkime_field_getcb_tcpflags_ack, NULL);
    arkime_field_by_exp_add_internal("tcpflags.psh", ARKIME_FIELD_TYPE_INT, arkime_field_getcb_tcpflags_psh, NULL);
    arkime_field_by_exp_add_internal("tcpflags.rst", ARKIME_FIELD_TYPE_INT, arkime_field_getcb_tcpflags_rst, NULL);
    arkime_field_by_exp_add_internal("tcpflags.fin", ARKIME_FIELD_TYPE_INT, arkime_field_getcb_tcpflags_fin, NULL);
    arkime_field_by_exp_add_internal("tcpflags.urg", ARKIME_FIELD_TYPE_INT, arkime_field_getcb_tcpflags_urg, NULL);
    arkime_field_by_exp_add_internal("tcpflags.ece", ARKIME_FIELD_TYPE_INT, arkime_field_getcb_tcpflags_ece, NULL);
    arkime_field_by_exp_add_internal("tcpflags.cwr", ARKIME_FIELD_TYPE_INT, arkime_field_getcb_tcpflags_cwr, NULL);
    arkime_field_by_exp_add_internal("tcpflags.ae", ARKIME_FIELD_TYPE_INT, arkime_field_getcb_tcpflags_ae, NULL);
    arkime_field_by_exp_add_internal("tcpflags.srcZero", ARKIME_FIELD_TYPE_INT, arkime_field_getcb_tcpflags_srcZero, NULL);
    arkime_field_by_exp_add_internal("tcpflags.dstZero", ARKIME_FIELD_TYPE_INT, arkime_field_getcb_tcpflags_dstZero, NULL);
    arkime_field_by_exp_add_internal("tcp.synSet", ARKIME_FIELD_TYPE_INT, arkime_field_getcb_tcp_synSet, NULL);

    arkime_field_by_exp_add_internal("packets.src", ARKIME_FIELD_TYPE_INT, arkime_field_getcb_packets_src, NULL);
    arkime_field_by_exp_add_internal("packets.dst", ARKIME_FIELD_TYPE_INT, arkime_field_getcb_packets_dst, NULL);
    arkime_field_by_exp_add_internal("databytes.src", ARKIME_FIELD_TYPE_INT, arkime_field_getcb_databytes_src, NULL);
    arkime_field_by_exp_add_internal("databytes.dst", ARKIME_FIELD_TYPE_INT, arkime_field_getcb_databytes_dst, NULL);
    arkime_field_by_exp_add_internal("communityId", ARKIME_FIELD_TYPE_STR, arkime_field_getcb_community_id, NULL);

    arkime_field_by_exp_add_internal("ip.dst:port", ARKIME_FIELD_TYPE_STR, arkime_field_getcb_dst_ip_port, NULL);
    arkime_field_by_exp_add_internal("dst.ip:port", ARKIME_FIELD_TYPE_STR, arkime_field_getcb_dst_ip_port, NULL);

    // Wait until about to start listening to remap
    memset(fieldOpsRemap, -1, sizeof(fieldOpsRemap));
    g_timeout_add(0, arkime_field_load_field_remap, 0);
}
/******************************************************************************/
void arkime_field_exit()
{
    ArkimeFieldInfo_t *info;

    // Remove those that are in both db & exp hash
    HASH_FORALL_POP_HEAD2(d_, fieldsByDb, info) {
        HASH_REMOVE(e_, fieldsByExp, info);
        arkime_field_free_info(info);
    }

    // Remove those that are only in exp
    HASH_FORALL_POP_HEAD2(e_, fieldsByExp, info) {
        arkime_field_free_info(info);
    }
}
