/* molua.c  -- lua interface
 *
 * Copyright 2012-2017 AOL Inc. All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 */


#include "arkimeconfig.h"
#include "molua.h"
/******************************************************************************/

extern ArkimeConfig_t        config;

lua_State *Ls[ARKIME_MAX_PACKET_THREADS];
lua_State *readerLs[MAX_INTERFACES * MAX_THREADS_PER_INTERFACE];

__thread int molua_readerThread = -1;
__thread int molua_loading;
int molua_packetCbs;

int molua_pluginIndex;

LOCAL GPtrArray *filesLoaded;

/******************************************************************************/
void molua_stackDump(lua_State *L)
{
    int i;
    int top = lua_gettop(L);
    for (i = 1; i <= top; i++) {  /* repeat for each level */
        int t = lua_type(L, i);
        switch (t) {

        case LUA_TSTRING:  /* strings */
            printf("`%s'", lua_tostring(L, i));
            break;

        case LUA_TBOOLEAN:  /* booleans */
            printf(lua_toboolean(L, i) ? "true" : "false");
            break;

        case LUA_TNUMBER:  /* numbers */
            printf("%g", lua_tonumber(L, i));
            break;

        default:  /* other values */
            printf("%s", lua_typename(L, t));
            break;

        }
        printf("  ");  /* put a separator */
    }
    printf("\n");  /* end the listing */
}
/******************************************************************************/
LOCAL int M_expression_to_fieldId(lua_State *L)
{
    if (lua_gettop(L) != 1 || !lua_isstring(L, 1)) {
        return luaL_error(L, "usage: <field expression>");
    }

    // A field that doesn't exist is -1, not a reason to exit
    int pos = arkime_field_by_exp_ignore_error(lua_tostring(L, 1));
    lua_pushinteger(L, pos);

    return 1;
}
/******************************************************************************/
// Every packet thread interpreter loads the same scripts in the same order, so the
// Nth Arkime.on in each is the same subscription, added to the event once.
typedef struct {
    char     *name;
    int       ref[ARKIME_MAX_PACKET_THREADS];
} MoluaEventSub_t;

LOCAL GPtrArray *eventSubs;
LOCAL int        eventSubCount[ARKIME_MAX_PACKET_THREADS];

/******************************************************************************/
LOCAL void molua_event_cb(ArkimeSession_t *session, int UNUSED(event), const ArkimeEventArg_t *args, int nargs, void *uw)
{
    MoluaEventSub_t *sub = uw;
    lua_State       *L = Ls[session->thread];

    // This thread's script didn't subscribe, its scripts can differ by a condition
    if (!sub->ref[session->thread])
        return;

    lua_rawgeti(L, LUA_REGISTRYINDEX, sub->ref[session->thread]);
    molua_pushArkimeSession(L, session);
    // Every argument in the event's order, lua drops the ones the function doesn't take
    for (int i = 0; i < nargs; i++) {
        if (args[i].type == 'i')
            lua_pushinteger(L, args[i].num);
        else
            lua_pushlstring(L, args[i].str, args[i].len);
    }

    if (lua_pcall(L, 1 + nargs, 0, 0) != 0) {
        LOG_RATE(60, "ERROR - lua handler for event '%s' failed, skipping: %s", sub->name, lua_tostring(L, -1));
        lua_pop(L, 1);
    }
}
/******************************************************************************/
// Arkime.on(event, [filters table,] function(session, <event arguments in order>))
LOCAL int M_on(lua_State *L)
{
    const int top = lua_gettop(L);
    if (top < 2 || top > 3 || lua_type(L, 1) != LUA_TSTRING || !lua_isfunction(L, top) || lua_iscfunction(L, top) || (top == 3 && !lua_istable(L, 2))) {
        return luaL_error(L, "usage: <event> [<filters table>] <function>");
    }

    if (!molua_loading) {
        return luaL_error(L, "on can only be called at start up");
    }

    // Reader interpreters load the scripts too but don't see sessions
    const int thread = molua_packet_thread(L);
    if (thread < 0)
        return 0;

    const char      *name = lua_tostring(L, 1);
    const guint      n = eventSubCount[thread];
    MoluaEventSub_t *sub;

    if (!eventSubs)
        eventSubs = g_ptr_array_new();

    if (n < eventSubs->len) {
        sub = g_ptr_array_index(eventSubs, n);
        if (strcmp(sub->name, name) != 0)
            return luaL_error(L, "event subscriptions must be the same in every packet thread, got '%s' where the first thread had '%s'", name, sub->name);
    } else {
        // Copied, a number converted to a string is only on the stack
        char       *filterArgs[ARKIME_EVENT_MAX_FILTERS];
        char       *filterValues[ARKIME_EVENT_MAX_FILTERS];
        int         numFilters = 0;

        if (top == 3) {
            lua_pushnil(L);
            while (lua_next(L, 2)) {
                if (numFilters >= ARKIME_EVENT_MAX_FILTERS)
                    return luaL_error(L, "at most %d filters for an event", ARKIME_EVENT_MAX_FILTERS);
                if (lua_type(L, -2) != LUA_TSTRING || !lua_isstring(L, -1))
                    return luaL_error(L, "filters must be argument name = string or number");
                filterArgs[numFilters] = g_strdup(lua_tostring(L, -2));
                filterValues[numFilters] = g_strdup(lua_tostring(L, -1));
                numFilters++;
                lua_pop(L, 1);
            }
        }

        sub = ARKIME_TYPE_ALLOC0(MoluaEventSub_t);
        sub->name = g_strdup(name);
        g_ptr_array_add(eventSubs, sub);
        arkime_event_subscribe(name, numFilters, (const char **)filterArgs, (const char **)filterValues, molua_event_cb, sub);
        for (int f = 0; f < numFilters; f++) {
            g_free(filterArgs[f]);
            g_free(filterValues[f]);
        }
    }

    lua_pushvalue(L, top);
    sub->ref[thread] = luaL_ref(L, LUA_REGISTRYINDEX);
    eventSubCount[thread]++;
    return 0;
}
/******************************************************************************/
LOCAL int M_field_define(lua_State *L)
{
    if (lua_gettop(L) != 2 || !lua_isstring(L, 1) || !lua_isstring(L, 2)) {
        return luaL_error(L, "usage: <field expression> <field definition>");
    }

    if (!molua_loading) {
        return luaL_error(L, "field_define can only be called at start up");
    }

    // Every interpreter runs the script, only the first one defines the field
    int pos;
    if (molua_is_first(L))
        pos = arkime_field_define_text_full((char *)lua_tostring(L, 1), lua_tostring(L, 2), NULL);
    else
        pos = arkime_field_by_exp_ignore_error(lua_tostring(L, 1)); // -1 like the first one got for a bad definition
    lua_pushinteger(L, pos);

    return 1;
}
/******************************************************************************/
// Arkime.config(key [, value to return when the key isn't set])
LOCAL int M_config(lua_State *L)
{
    char *value = arkime_config_str(NULL, luaL_checkstring(L, 1), NULL);
    if (value) {
        lua_pushstring(L, value);
        g_free(value);
    } else {
        lua_settop(L, 2);
    }
    return 1;
}
/******************************************************************************/
// Inside a coroutine L is the coroutine, the interpreter is its main thread
LOCAL const lua_State *molua_main_state(lua_State *L)
{
    lua_rawgeti(L, LUA_REGISTRYINDEX, LUA_RIDX_MAINTHREAD);
    const lua_State *main = lua_tothread(L, -1);
    lua_pop(L, 1);
    return main ? main : L;
}
/******************************************************************************/
// The packet thread that owns the interpreter, or -1 for a reader interpreter
int molua_packet_thread(lua_State *L)
{
    const lua_State *main = molua_main_state(L);
    for (int thread = 0; thread < config.packetThreads; thread++) {
        if (main == Ls[thread])
            return thread;
    }
    return -1;
}
/******************************************************************************/
// Every interpreter runs the scripts, only the first one registers things with capture
gboolean molua_is_first(lua_State *L)
{
    return molua_main_state(L) == Ls[0];
}
/******************************************************************************/
// Arkime.nets("$internal;192.0.2.0/24") for session:in_nets, ips, cidrs and ip shortcuts
LOCAL int M_nets(lua_State *L)
{
    if (!molua_loading) {
        return luaL_error(L, "nets can only be called at start up");
    }

    lua_pushlightuserdata(L, arkime_nets_get(luaL_checkstring(L, 1)));
    return 1;
}
/******************************************************************************/
// A lua value as a detection spec value, a table is a list
LOCAL void molua_spec_value(lua_State *L, int index, GString *spec)
{
    if (lua_type(L, index) == LUA_TBOOLEAN) {
        g_string_append(spec, lua_toboolean(L, index) ? "true" : "false");
    } else if (lua_type(L, index) == LUA_TTABLE) {
        const lua_Integer n = luaL_len(L, index);
        for (lua_Integer i = 1; i <= n; i++) {
            lua_geti(L, index, i);
            if (i > 1)
                g_string_append_c(spec, ',');
            g_string_append(spec, luaL_tolstring(L, -1, NULL));
            lua_pop(L, 2);
        }
    } else {
        g_string_append(spec, luaL_tolstring(L, index, NULL));
        lua_pop(L, 1);
    }
}
/******************************************************************************/
// Arkime.counter("name", windowSeconds, maxKeys), returns the counter for session:count
LOCAL int M_counter(lua_State *L)
{
    // There are a fixed number of counters, a script making them as it runs would use them up
    if (!molua_loading)
        return luaL_error(L, "Arkime.counter can only be called while the script loads");

    lua_pushinteger(L, arkime_counter_define(luaL_checkstring(L, 1), luaL_checkinteger(L, 2), luaL_optinteger(L, 3, 0)));
    return 1;
}
/******************************************************************************/
LOCAL gint molua_str_cmp(gconstpointer a, gconstpointer b)
{
    return strcmp(*(char *const *)a, *(char *const *)b);
}
/******************************************************************************/
// Arkime.detection_define("id", {name=, severity=, category=, cve=, mitre=, scope=, suppress=, ...})
// or with the spec string, returns the rule for session:detect
LOCAL int M_detection_define(lua_State *L)
{
    if (!molua_loading)
        return luaL_error(L, "Arkime.detection_define can only be called while the script loads");

    const char *id = luaL_checkstring(L, 1);

    if (lua_type(L, 2) != LUA_TTABLE) {
        lua_pushinteger(L, arkime_detection_define(id, luaL_optstring(L, 2, "")));
        return 1;
    }

    // Each interpreter walks a table in its own order, sorted keys give them all the same spec
    GPtrArray *keys = g_ptr_array_new_with_free_func(g_free);
    lua_pushnil(L);
    while (lua_next(L, 2)) {
        if (lua_type(L, -2) == LUA_TSTRING)
            g_ptr_array_add(keys, g_strdup(lua_tostring(L, -2)));
        lua_pop(L, 1);
    }
    g_ptr_array_sort(keys, molua_str_cmp);

    GString *spec = g_string_new(NULL);
    for (guint k = 0; k < keys->len; k++) {
        const char *key = g_ptr_array_index(keys, k);
        if (spec->len)
            g_string_append_c(spec, ';');
        g_string_append_printf(spec, "%s:", key);
        lua_getfield(L, 2, key);
        molua_spec_value(L, lua_gettop(L), spec);
        lua_pop(L, 1);
    }
    g_ptr_array_free(keys, TRUE);

    const int rule = arkime_detection_define(id, spec->str);
    g_string_free(spec, TRUE);
    lua_pushinteger(L, rule);
    return 1;
}
/******************************************************************************/
LOCAL void luaopen_arkime(lua_State *L)
{
    static const struct luaL_Reg methods[] = {
        { NULL, NULL }
    };

    static const struct luaL_Reg functions[] = {
        {"expression_to_fieldId", M_expression_to_fieldId},
        {"field_get", M_expression_to_fieldId},
        {"field_define", M_field_define},
        {"config", M_config},
        {"on", M_on},
        {"nets", M_nets},
        {"detection_define", M_detection_define},
        {"counter", M_counter},
        { NULL, NULL }
    };

    luaL_newmetatable(L, "Arkime");
    lua_pushvalue(L, -1);
    lua_setfield(L, -2, "__index");
    luaL_setfuncs(L, methods, 0);
    luaL_newlib(L, functions);

    lua_pushstring(L, VERSION);
    lua_setfield(L, -2, "VERSION");
    lua_pushstring(L, CONFIG_PREFIX);
    lua_setfield(L, -2, "CONFIG_PREFIX");
    lua_pushinteger(L, ARKIME_API_VERSION);
    lua_setfield(L, -2, "API_VERSION");

    lua_setglobal(L, "Arkime");
}
/******************************************************************************/
LOCAL lua_State *molua_new_state()
{
    lua_State *L = luaL_newstate();
    luaL_openlibs(L);
    luaopen_arkime(L);
    luaopen_arkimehttpservice(L);
    luaopen_arkimesession(L);
    luaopen_arkimedata(L);
    luaopen_arkimepacket(L);
    lua_settop(L, 0);
    return L;
}
/******************************************************************************/
LOCAL int molua_load_file(const char *name)
{
    int thread;
    molua_loading = 1;
    for (thread = 0; thread < config.packetThreads; thread++) {
        lua_State *L = Ls[thread];
        // The same as a python script, one that fails to load is logged and capture carries on
        if (luaL_loadfile(L, name) || lua_pcall(L, 0, 0, 0)) {
            LOG("ERROR - loading %s: %s", name, lua_tostring(L, -1));
            lua_pop(L, 1);
        }
    }
    molua_loading = 0;

    // The reader interpreters load the same files when they start
    g_ptr_array_add(filesLoaded, g_strdup(name));
    return 0;
}
/******************************************************************************/
// Packet callbacks run on the reader threads, which can't share the packet thread
// interpreters. Only pay for the extra interpreters when a script uses them.
LOCAL uint32_t molua_reader_thread_init(int thread, void UNUSED(*uw), void UNUSED(*cbuw))
{
    if (!molua_packetCbs || thread < 0 || thread >= (int)ARRAY_LEN(readerLs))
        return 0;

    if (readerLs[thread])
        lua_close(readerLs[thread]);

    molua_readerThread = thread;
    lua_State *L = readerLs[thread] = molua_new_state();

    molua_loading = 1;
    for (guint i = 0; i < filesLoaded->len; i++) {
        const char *name = g_ptr_array_index(filesLoaded, i);
        if (luaL_loadfile(L, name) || lua_pcall(L, 0, 0, 0)) {
            LOG("ERROR - loading %s for reader thread %d: %s", name, thread, lua_tostring(L, -1));
            lua_pop(L, 1);
        }
    }
    molua_loading = 0;

    return 0;
}
/******************************************************************************/
LOCAL uint32_t molua_reader_thread_exit(int thread, void UNUSED(*uw), void UNUSED(*cbuw))
{
    if (thread < 0 || thread >= (int)ARRAY_LEN(readerLs) || !readerLs[thread])
        return 0;

    lua_close(readerLs[thread]);
    readerLs[thread] = NULL;
    return 0;
}
/******************************************************************************/
void arkime_plugin_init()
{
    molua_pluginIndex = arkime_plugins_register("lua", TRUE);

    arkime_register_load_extension(".lua", molua_load_file);

    filesLoaded = g_ptr_array_new_with_free_func(g_free);

    int thread;
    for (thread = 0; thread < config.packetThreads; thread++) {
        Ls[thread] = molua_new_state();
    }

    arkime_add_named_func("arkime_reader_thread_init", molua_reader_thread_init, NULL);
    arkime_add_named_func("arkime_reader_thread_exit", molua_reader_thread_exit, NULL);

    char **names = arkime_config_str_list(NULL, "luaFiles", NULL);
    if (names && names[0]) {
        int i;
        for (i = 0; names[i]; i++) {
            molua_load_file(names[i]);
        }
    }
    g_strfreev(names);
}
