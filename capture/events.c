/******************************************************************************/
/* events.c  -- Named protocol events that parsers publish and plugins, lua or
 *              python subscribe to, with filters on the arguments checked here
 *
 * Copyright Andy Wick
 *
 * SPDX-License-Identifier: Apache-2.0
 */
#include "arkime.h"

extern ArkimeConfig_t        config;

typedef struct {
    char    *argName;
    char    *str;
    int64_t  num;
    int      strLen;
    int      arg;       // Index into the event args, -1 until the event is defined
} ArkimeEventFilter_t;

typedef struct arkime_event_sub {
    struct arkime_event_sub *next;
    ArkimeEventCb            cb;
    void                    *uw;
    ArkimeEventFilter_t      filters[ARKIME_EVENT_MAX_FILTERS];
    int                      numFilters;
} ArkimeEventSub_t;

typedef struct {
    char             *name;
    char             *spec;       // NULL until a parser defines the event
    char             *argNames;   // "method,target,uri_path", for error messages
    char             *argName[ARKIME_EVENT_MAX_ARGS];
    ArkimeEventSub_t *subs;
    char              argType[ARKIME_EVENT_MAX_ARGS];
    int               nargs;
} ArkimeEvent_t;

// Id 0 is never used, so an event id a parser hasn't set has no listeners
LOCAL ArkimeEvent_t events[ARKIME_EVENT_MAX];
LOCAL int           numEvents = 1;

uint16_t            arkimeEventListeners[ARKIME_EVENT_MAX];

/******************************************************************************/
LOCAL int arkime_event_get(const char *name)
{
    for (int i = 1; i < numEvents; i++) {
        if (strcmp(events[i].name, name) == 0)
            return i;
    }

    if (numEvents >= ARKIME_EVENT_MAX)
        LOGEXIT("ERROR - Too many events, can't add '%s'", name);

    events[numEvents].name = g_strdup(name);
    return numEvents++;
}
/******************************************************************************/
LOCAL void arkime_event_resolve(const ArkimeEvent_t *event, ArkimeEventSub_t *sub)
{
    for (int f = 0; f < sub->numFilters; f++) {
        ArkimeEventFilter_t *filter = &sub->filters[f];

        for (int a = 0; a < event->nargs; a++) {
            if (strcmp(event->argName[a], filter->argName) == 0) {
                filter->arg = a;
                break;
            }
        }

        if (filter->arg < 0)
            LOGEXIT("ERROR - Event '%s' has no argument '%s' to filter on, its arguments are: %s", event->name, filter->argName, event->argNames);

        if (event->argType[filter->arg] == 'b')
            LOGEXIT("ERROR - Event '%s' argument '%s' is bytes, can't filter on it", event->name, filter->argName);

        if (event->argType[filter->arg] == 'i') {
            char *end;
            filter->num = g_ascii_strtoll(filter->str, &end, 0);
            if (end == filter->str || *end)
                LOGEXIT("ERROR - Event '%s' argument '%s' is a number, can't filter on '%s'", event->name, filter->argName, filter->str);
        }
    }
}
/******************************************************************************/
int arkime_event_define(const char *name, const char *spec)
{
    const int      id = arkime_event_get(name);
    ArkimeEvent_t *event = &events[id];

    if (event->spec) {
        if (strcmp(event->spec, spec) != 0)
            LOGEXIT("ERROR - Event '%s' defined twice, with '%s' and '%s'", name, event->spec, spec);
        return id;
    }

    event->spec = g_strdup(spec);

    GString *names = g_string_new(NULL);
    char   **parts = g_strsplit(spec, ",", 0);
    for (int i = 0; parts[i]; i++) {
        char *colon = strchr(parts[i], ':');
        if (!colon || !colon[1] || !strchr("sib", colon[1]) || colon[2] != 0 || colon == parts[i])
            LOGEXIT("ERROR - Event '%s' argument '%s' should be name:s, name:i or name:b", name, parts[i]);
        if (event->nargs >= ARKIME_EVENT_MAX_ARGS)
            LOGEXIT("ERROR - Event '%s' has more than %d arguments", name, ARKIME_EVENT_MAX_ARGS);

        *colon = 0;
        event->argName[event->nargs] = g_strdup(parts[i]);
        event->argType[event->nargs] = colon[1];
        event->nargs++;

        if (names->len)
            g_string_append_c(names, ',');
        g_string_append(names, parts[i]);
    }
    g_strfreev(parts);
    event->argNames = g_string_free(names, FALSE);

    for (ArkimeEventSub_t *sub = event->subs; sub; sub = sub->next) {
        arkime_event_resolve(event, sub);
    }

    return id;
}
/******************************************************************************/
// Every subscriber gets all of the event's arguments in the order it defines them. Filters
// name an argument, a name the event doesn't have exits at start up.
int arkime_event_subscribe(const char *name, int numFilters, const char **filterArgs, const char **filterValues, ArkimeEventCb cb, void *uw)
{
    const int      id = arkime_event_get(name);
    ArkimeEvent_t *event = &events[id];

    if (numFilters > ARKIME_EVENT_MAX_FILTERS)
        LOGEXIT("ERROR - Event '%s' subscribed with more than %d filters", name, ARKIME_EVENT_MAX_FILTERS);

    ArkimeEventSub_t *sub = ARKIME_TYPE_ALLOC0(ArkimeEventSub_t);
    sub->cb = cb;
    sub->uw = uw;
    sub->numFilters = numFilters;
    for (int f = 0; f < numFilters; f++) {
        sub->filters[f].argName = g_strdup(filterArgs[f]);
        sub->filters[f].str     = g_strdup(filterValues[f]);
        sub->filters[f].strLen  = strlen(filterValues[f]);
        sub->filters[f].arg     = -1;
    }

    if (event->spec)
        arkime_event_resolve(event, sub);

    // Keep subscription order, subscribers are called in the order they subscribed
    // A rules reload can subscribe while packet threads walk the list
    ArkimeEventSub_t **tail = &event->subs;
    while (*tail)
        tail = &(*tail)->next;
    ARKIME_THREAD_ATOMIC_STORE(*tail, sub);

    arkimeEventListeners[id]++;
    return id;
}
/******************************************************************************/
LOCAL inline gboolean arkime_event_filter_str(const ArkimeEventFilter_t *filter, const char *str, int len)
{
    return len == filter->strLen && g_ascii_strncasecmp(str, filter->str, len) == 0;
}
/******************************************************************************/
// Would any subscriber be called if string argument arg had this value?  Lets a
// parser skip the work of building an event, like collecting a header value.
gboolean arkime_event_wants_str(int id, int arg, const char *str, int len)
{
    for (const ArkimeEventSub_t *sub = events[id].subs; sub; sub = sub->next) {
        gboolean wanted = TRUE;
        for (int f = 0; f < sub->numFilters; f++) {
            if (sub->filters[f].arg == arg && !arkime_event_filter_str(&sub->filters[f], str, len)) {
                wanted = FALSE;
                break;
            }
        }
        if (wanted)
            return TRUE;
    }
    return FALSE;
}
/******************************************************************************/
void arkime_event_fire(int id, ArkimeSession_t *session, const ArkimeEventArg_t *args, int nargs)
{
    const ArkimeEvent_t *event = &events[id];

    if (nargs != event->nargs) {
        LOG_RATE(60, "ERROR - Event '%s' fired with %d arguments, defined with %d", event->name, nargs, event->nargs);
        return;
    }

    for (const ArkimeEventSub_t *sub = event->subs; sub; sub = sub->next) {
        int f;
        for (f = 0; f < sub->numFilters; f++) {
            const ArkimeEventFilter_t *filter = &sub->filters[f];
            const ArkimeEventArg_t    *arg = &args[filter->arg];

            if (arg->type == 'i') {
                if (arg->num != filter->num)
                    break;
            } else if (!arkime_event_filter_str(filter, arg->str, arg->len)) {
                break;
            }
        }
        if (f == sub->numFilters)
            sub->cb(session, id, args, nargs, sub->uw);
    }
}
/******************************************************************************/
// Called once everything is loaded, a subscription to an event nothing defines
// is almost always a typo
void arkime_event_check()
{
    for (int i = 1; i < numEvents; i++) {
        if (events[i].spec)
            continue;

        GString *known = g_string_new(NULL);
        for (int k = 1; k < numEvents; k++) {
            if (!events[k].spec)
                continue;
            if (known->len)
                g_string_append(known, ", ");
            g_string_append(known, events[k].name);
        }
        LOG("WARNING - Event '%s' has a subscriber but nothing defines it so it will never fire, defined events: %s", events[i].name, known->str);
        g_string_free(known, TRUE);
    }
}
/******************************************************************************/
void arkime_event_exit()
{
    for (int i = 1; i < numEvents; i++) {
        ArkimeEvent_t *event = &events[i];

        ArkimeEventSub_t *sub;
        while ((sub = event->subs)) {
            event->subs = sub->next;
            for (int f = 0; f < sub->numFilters; f++) {
                g_free(sub->filters[f].argName);
                g_free(sub->filters[f].str);
            }
            ARKIME_TYPE_FREE(ArkimeEventSub_t, sub);
        }

        for (int a = 0; a < event->nargs; a++) {
            g_free(event->argName[a]);
        }
        g_free(event->argNames);
        g_free(event->spec);
        g_free(event->name);
        arkimeEventListeners[i] = 0;
    }
    memset(events, 0, sizeof(events));
    numEvents = 1;
}
