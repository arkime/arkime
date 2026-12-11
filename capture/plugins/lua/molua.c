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
LOCAL int molua_parser_load(const char *path)
{
    return molua_load_file(path);
}
/******************************************************************************/
LOCAL int molua_plugin_load(const char *path)
{
    return molua_load_file(path);
}
/******************************************************************************/
void arkime_plugin_init()
{
    molua_pluginIndex = arkime_plugins_register("lua", TRUE);

    arkime_parsers_register_load_extension(".lua", molua_parser_load);
    arkime_plugins_register_load_extension(".lua", molua_plugin_load);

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
