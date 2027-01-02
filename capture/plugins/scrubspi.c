/*
 * Scrub data before sending to ES.
 *
 * 1) Add scrubspi.so to plugins in config
 *
 * 2) Configure the fields to scrub, the first character after the = is used as the delimiter.
 *
 *   Prior to 0.17) a single variable of scrubspi=fieldexp1,fieldexp2=/search regex/replace string/   example: scrubspi=http.uri=/github/foohub/
 *   Since 0.17) create a section called [scrubspi] with each line being one expression
 *     [scrubspi]
 *     http.uri=/github/foohub/
 *     asn.dst=:AOL:EXAMPLE:
 *
 * SPDX-License-Identifier: Apache-2.0
 */
#include "arkime.h"

extern ArkimeConfig_t        config;

typedef struct {
    int     pos;
    GRegex *search;
    char   *replace;
} SS_t;

#define MAX_SS 100
LOCAL int                ssLen;
LOCAL SS_t               ss[MAX_SS];


/******************************************************************************/
// The new value, or NULL if there is nothing to change. Packet strings can be invalid UTF-8, which
// must never be given to a UTF-8 regex. If matching fails the whole value is replaced, not kept.
LOCAL gchar *scrubspi_replace(const SS_t *s, const char *str)
{
    GError *error = NULL;
    gchar  *valid = g_utf8_validate(str, -1, NULL) ? NULL : g_utf8_make_valid(str, -1);
    gchar  *newstr = NULL;

    if (valid)
        str = valid;

    if (g_regex_match_full(s->search, str, -1, 0, 0, NULL, &error))
        newstr = g_regex_replace(s->search, str, -1, 0, s->replace, 0, &error);

    if (error) {
        LOG_RATE(60, "ERROR - scrubspi match failed, replacing the whole value: %s", error->message);
        g_error_free(error);
        g_free(newstr);
        newstr = g_strdup(s->replace);
    }
    g_free(valid);
    return newstr;
}
/******************************************************************************/
LOCAL void scrubspi_plugin_save(ArkimeSession_t *session, int UNUSED(final))
{
    int                          s;
    guint                        i;
    gchar                       *newstr;
    const ArkimeStringHashStd_t *shash;
    ArkimeString_t              *hstring;

    for (s = 0; s < ssLen; s++) {
        const int pos = ss[s].pos;
        if (pos >= session->maxFields || !session->fields[pos])
            continue;

        const ArkimeFieldInfo_t *field = config.fields[pos];
        switch (field->type) {
        case ARKIME_FIELD_TYPE_STR:
            newstr = scrubspi_replace(&ss[s], session->fields[pos]->str);
            if (newstr) {
                g_free(session->fields[pos]->str);
                session->fields[pos]->str = newstr;
            }
            break;
        case ARKIME_FIELD_TYPE_STR_ARRAY:
            for (i = 0; i < session->fields[pos]->sarray->len; i++) {
                newstr = scrubspi_replace(&ss[s], g_ptr_array_index(session->fields[pos]->sarray, i));
                if (newstr) {
                    g_free(g_ptr_array_index(session->fields[pos]->sarray, i));
                    g_ptr_array_index(session->fields[pos]->sarray, i) = newstr;
                }
            }
            break;
        case ARKIME_FIELD_TYPE_STR_HASH:
            shash = session->fields[pos]->shash;
            HASH_FORALL2(s_, *shash, hstring) {
                newstr = scrubspi_replace(&ss[s], hstring->str);
                if (newstr) {
                    g_free(hstring->str);
                    hstring->str = newstr;
                    hstring->len = MIN(strlen(newstr), 0x7fff);
                }
            }

            break;
        case ARKIME_FIELD_TYPE_STR_GHASH: {
            GHashTableIter iter;
            GHashTable    *ghash = g_hash_table_new_full(arkime_string_hash_keyed, g_str_equal, g_free, NULL);
            gpointer       ikey;

            g_hash_table_iter_init(&iter, session->fields[pos]->ghash);
            while (g_hash_table_iter_next(&iter, &ikey, NULL)) {
                newstr = scrubspi_replace(&ss[s], ikey);
                if (!newstr)
                    newstr = g_strdup(ikey);
                g_hash_table_add(ghash, newstr);
            }
            g_hash_table_destroy(session->fields[pos]->ghash);
            session->fields[pos]->ghash = ghash;
            break;
        }
        case ARKIME_FIELD_TYPE_INT:
        case ARKIME_FIELD_TYPE_INT_ARRAY:
        case ARKIME_FIELD_TYPE_INT_ARRAY_UNIQUE:
        case ARKIME_FIELD_TYPE_INT_HASH:
        case ARKIME_FIELD_TYPE_INT_GHASH:
        case ARKIME_FIELD_TYPE_FLOAT:
        case ARKIME_FIELD_TYPE_FLOAT_ARRAY:
        case ARKIME_FIELD_TYPE_FLOAT_GHASH:
        case ARKIME_FIELD_TYPE_IP:
        case ARKIME_FIELD_TYPE_IP_GHASH:
        case ARKIME_FIELD_TYPE_OBJECT:
            // Unsupported
            break;
        } /* switch */
    }
}
/******************************************************************************/
LOCAL void scrubspi_add_entry(const char *key, const char *value)
{
    char spliton[2] = {0, 0};
    spliton[0] = value[0];

    // g_strsplit returns NULL on an empty delimiter
    if (spliton[0] == 0)
        CONFIGEXIT("'%s=' has no value, should be '/search pcre/replace literal/', where the '/' can be any char in all three places", key);

    char **values = g_strsplit(value + 1, spliton, 0);

    if (!values[0] || !values[1])
        CONFIGEXIT("'%s' bad format, should be '/search pcre/replace literal/', where the '/' can be any char in all three places", value);

    GError *error = NULL;
    GRegex *search = g_regex_new(values[0], G_REGEX_OPTIMIZE, 0, &error);
    if (!search || error)
        CONFIGEXIT("Couldn't compile %s %s", values[0], arkime_gerror_message(error));

    char **keys = g_strsplit(key, ",", 0);

    int j;
    for (j = 0; keys[j]; j++) {
        int pos = arkime_field_by_exp(keys[j]);
        if (pos == -1)
            CONFIGEXIT("Field %s in section [scrubspi] not found", keys[j]);
        if (ssLen >= MAX_SS)
            CONFIGEXIT("Too many [scrubspi] items, max is %d", MAX_SS);
        const ArkimeFieldInfo_t *field = config.fields[pos];
        if (field->getCb)
            CONFIGEXIT("Field %s in [scrubspi] can't be changed, its value is made from other data when it is needed", keys[j]);
        if (field->type != ARKIME_FIELD_TYPE_STR &&
            field->type != ARKIME_FIELD_TYPE_STR_ARRAY &&
            field->type != ARKIME_FIELD_TYPE_STR_HASH &&
            field->type != ARKIME_FIELD_TYPE_STR_GHASH) {
            CONFIGEXIT("Field %s in [scrubspi] is not of type string", keys[j]);
        }
        ss[ssLen].pos     = pos;
        ss[ssLen].search  = search;
        ss[ssLen].replace = g_strdup(values[1]);
        ssLen++;
    }
    g_strfreev(keys);
    g_strfreev(values);
}
/******************************************************************************/
void arkime_plugin_init()
{
    arkime_plugins_register("scrubspi", FALSE);

    arkime_plugins_set_cb("scrubspi",
                          NULL,
                          NULL,
                          NULL,
                          NULL,
                          scrubspi_plugin_save,
                          NULL,
                          NULL,
                          NULL
                         );

    gsize keys_len;
    gchar **keys = arkime_config_section_keys(NULL, "scrubspi", &keys_len);
    if (!keys)
        CONFIGEXIT("Missing [scrubspi] section in config file");

    if (keys_len == 0)
        LOG("WARNING - [scrubspi] section is empty");

    gsize i;
    for (i = 0; i < keys_len; i++) {
        char *value = arkime_config_section_str(NULL, "scrubspi", keys[i], NULL);
        if (value == NULL)
            CONFIGEXIT("No value for %s in section [scrubspi]", keys[i]);

        scrubspi_add_entry(keys[i], value);
        g_free(value);
    }
    g_strfreev(keys);
}
