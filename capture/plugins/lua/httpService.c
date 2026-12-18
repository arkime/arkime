/* httpService.c  -- lua interface to http.c
 *
 * Copyright 2012-2017 AOL Inc. All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 */
#include "molua.h"
/******************************************************************************/



typedef struct {
    long ref;
    int  serverRef;
    int  thread;
    int code;
    uint8_t *data;
    int len;
} LuaHttp_t;

/******************************************************************************/
LOCAL void *checkMHS(lua_State *L, int index)
{
    void **pmhs, *mhs;
    luaL_checktype(L, index, LUA_TUSERDATA);
    pmhs = (void **)luaL_checkudata(L, index, "ArkimeHttpService");
    if (pmhs == NULL) {
        luaL_argerror(L, index, lua_pushfstring(L, "ArkimeHttpService expected, got %s", luaL_typename(L, index)));
        return NULL;
    }
    mhs = *pmhs;
    if (!mhs)
        luaL_error(L, "null ArkimeHttpService");
    return mhs;
}
/******************************************************************************/
LOCAL void *pushMHS(lua_State *L, void *mhs)
{
    void **pmhs = (void **)lua_newuserdata(L, sizeof(void *));
    *pmhs = mhs;
    luaL_getmetatable(L, "ArkimeHttpService");
    lua_setmetatable(L, -2);
    return pmhs;
}

/******************************************************************************/
LOCAL int MHS_new(lua_State *L)
{
    if (lua_gettop(L) != 3 || !lua_isstring(L, 1) || !lua_isinteger(L, 2) || !lua_isinteger(L, 3)) {
        return luaL_error(L, "usage: <hosts:ports> <maxConnections> <maxRequests>");
    }

    // arkime_http_create_server exits capture when there isn't a single endpoint
    const char *h = lua_tostring(L, 1);
    while (*h == ',' || g_ascii_isspace(*h))
        h++;
    if (!*h) {
        return luaL_error(L, "hosts:ports doesn't have an endpoint");
    }

    // Scripts are also loaded into the reader interpreters, which can't make requests, so they get no server
    if (molua_packet_thread(L) < 0) {
        pushMHS(L, NULL);
        return 1;
    }

    void *server = arkime_http_create_server(lua_tostring(L, 1), lua_tointeger(L, 2), lua_tointeger(L, 3), 0);
    arkime_http_set_dont_free_response(server);
    pushMHS(L, server);
    return 1;
}
/******************************************************************************/
LOCAL void mhs_http_response_cb_process(ArkimeSession_t *UNUSED(session), gpointer uw1, gpointer UNUSED(uw2))
{
    LuaHttp_t *lhttp = uw1;

    lua_State *L = Ls[lhttp->thread];
    lua_rawgeti(L, LUA_REGISTRYINDEX, lhttp->ref);
    lua_pushinteger(L, lhttp->code);
    lua_pushlstring(L, (char *)lhttp->data, lhttp->len);

    if (lua_pcall(L, 2, 0, 0) != 0) {
        LOG_RATE(60, "ERROR - lua http service callback failed, skipping: %s", lua_tostring(L, -1));
        lua_pop(L, 1);
    }

    luaL_unref(L, LUA_REGISTRYINDEX, lhttp->ref);
    luaL_unref(L, LUA_REGISTRYINDEX, lhttp->serverRef);
    arkime_http_free_response(lhttp->data);
    ARKIME_TYPE_FREE(LuaHttp_t, lhttp);
}
/******************************************************************************/
LOCAL void mhs_http_response_cb(int code, uint8_t *data, int len, gpointer uw)
{
    LuaHttp_t *lhttp = uw;
    lhttp->code = code;
    lhttp->len = len;
    lhttp->data = data;

    // Need to get http data off main thread into local thread
    arkime_session_add_cmd_thread(lhttp->thread, lhttp, NULL, mhs_http_response_cb_process);
}
/******************************************************************************/
LOCAL int MHS_request(lua_State *L)
{
    if (config.debug > 2)
        molua_stackDump(L);

    if (lua_gettop(L) != 5 || !lua_isuserdata(L, 1) || !lua_isstring(L, 2) || !lua_isstring(L, 3) || !lua_isstring(L, 4) || !lua_isfunction(L, 5)) {
        return luaL_error(L, "usage: <server> <method> <path> <data> <function>");
    }

    // The response is delivered on the packet thread that owns this interpreter.
    // Scripts are also loaded into the reader interpreters, which have none.
    const int thread = molua_packet_thread(L);
    if (thread < 0) {
        lua_pushboolean(L, FALSE);
        return 1;
    }

    void *server = checkMHS(L, 1);

    // A number is only a string, with a length, once it has been converted
    size_t data_len, key_len;
    const char *body = lua_tolstring(L, 4, &data_len);
    const char *key = lua_tolstring(L, 3, &key_len);
    char *data;

    if (data_len > 0) {
        data = arkime_http_get_buffer(data_len);
        memcpy(data, body, data_len);
    } else {
        data = NULL;
    }

    LuaHttp_t *lhttp = ARKIME_TYPE_ALLOC(LuaHttp_t);
    lhttp->ref = luaL_ref(L, LUA_REGISTRYINDEX);
    lhttp->thread = thread;

    // The request uses the server until it is answered, so the service can't be collected, which
    // frees the server, just because the script dropped it right after making the request
    lua_pushvalue(L, 1);
    lhttp->serverRef = luaL_ref(L, LUA_REGISTRYINDEX);

    gboolean result;
    result = arkime_http_send(server,
                              lua_tostring(L, 2),   // method
                              key,
                              key_len,
                              data,
                              data_len,
                              NULL,
                              0,
                              mhs_http_response_cb,
                              lhttp);

    // arkime_http_send returns 0 on success, non-zero when dropped
    if (result != 0) {
        // Request dropped, the callback will never fire
        luaL_unref(L, LUA_REGISTRYINDEX, lhttp->ref);
        luaL_unref(L, LUA_REGISTRYINDEX, lhttp->serverRef);
        ARKIME_TYPE_FREE(LuaHttp_t, lhttp);
    }

    lua_pushboolean(L, result == 0);
    return 1;
}
/******************************************************************************/
LOCAL int MHS_gc(lua_State *L)
{
    if (lua_gettop(L) != 1 || !lua_isuserdata(L, 1)) {
        return luaL_error(L, "usage: <server>");
    }

    // A reader interpreter's service has no server
    void **pmhs = (void **)luaL_checkudata(L, 1, "ArkimeHttpService");
    if (!*pmhs)
        return 0;

    // Collected on a packet thread, http frees it on the main thread, which may still be using it
    arkime_http_free_server(*pmhs);
    *pmhs = NULL;
    return 0;
}
/******************************************************************************/
LOCAL int MHS_tostring(lua_State *L)
{
    lua_pushfstring(L, "ArkimeHttpService: %p", lua_touserdata(L, 1));
    return 1;
}

/******************************************************************************/
void luaopen_arkimehttpservice(lua_State *L)
{
    static const struct luaL_Reg methods[] = {
        {"__tostring", MHS_tostring},
        {"__gc", MHS_gc},
        {"request", MHS_request},
        { NULL, NULL }
    };

    static const struct luaL_Reg functions[] = {
        {"new", MHS_new},
        { NULL, NULL }
    };

    luaL_newmetatable(L, "ArkimeHttpService");
    lua_pushvalue(L, -1);
    lua_setfield(L, -2, "__index");
    luaL_setfuncs(L, methods, 0);
    luaL_newlib(L, functions);
    lua_setglobal(L, "ArkimeHttpService");
}
