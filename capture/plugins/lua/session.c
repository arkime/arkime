/* session.c  -- lua interface to session stuff
 *
 * Copyright 2012-2017 AOL Inc. All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 */
#include "molua.h"
#include <arpa/inet.h>
#include <sys/socket.h>
/******************************************************************************/

#define HTTP_CONSTANT(x) { MOLUA_REF_HTTP_ ##x, #x }

static struct {
    int value;
    const char *name;
} http_constants[] = {
    HTTP_CONSTANT(MESSAGE_BEGIN),
    HTTP_CONSTANT(URL),
    HTTP_CONSTANT(HEADER_FIELD),
    HTTP_CONSTANT(HEADER_FIELD_RAW),
    HTTP_CONSTANT(HEADER_VALUE),
    HTTP_CONSTANT(HEADERS_COMPLETE),
    HTTP_CONSTANT(BODY),
    HTTP_CONSTANT(MESSAGE_COMPLETE)
};

static const char *http_method_strings[] = {
#define XX(num, name, string) #string,
    HTTP_METHOD_MAP(XX)
#undef XX
    0
};

LOCAL  int                   certsField;

/******************************************************************************/
// Used to keep track of all the callbacks that should be called
LOCAL  char *callbackRefs[MOLUA_REF_SIZE][MOLUA_REF_MAX_CNT];
LOCAL  int   callbackRefsCnt[MOLUA_REF_SIZE];
LOCAL __thread ArkimeSession_t *molua_finalSaveSession; // The session the final save callbacks are running for

/******************************************************************************/
LOCAL void register_http_constants(lua_State *L)
{
    lua_pushstring(L, "HTTP");
    lua_newtable(L);

    for (size_t i = 0; i < ARRAY_LEN(http_constants); i++) {
        lua_pushstring(L, http_constants[i].name);
        lua_pushinteger(L, http_constants[i].value);
        lua_settable(L, -3);
    }
    lua_settable(L, -3);
}
/******************************************************************************/
LOCAL void register_port_constants(lua_State *L)
{
    static const struct {
        const char *name;
        int         value;
    } port_constants[] = {
        { "PORT_UDP_SRC",  ARKIME_PARSERS_PORT_UDP_SRC },
        { "PORT_UDP_DST",  ARKIME_PARSERS_PORT_UDP_DST },
        { "PORT_TCP_SRC",  ARKIME_PARSERS_PORT_TCP_SRC },
        { "PORT_TCP_DST",  ARKIME_PARSERS_PORT_TCP_DST },
        { "PORT_SCTP_SRC", ARKIME_PARSERS_PORT_SCTP_SRC },
        { "PORT_SCTP_DST", ARKIME_PARSERS_PORT_SCTP_DST }
    };

    for (size_t i = 0; i < ARRAY_LEN(port_constants); i++) {
        lua_pushinteger(L, port_constants[i].value);
        lua_setfield(L, -2, port_constants[i].name);
    }
}
/******************************************************************************/
LOCAL void *checkArkimeSession(lua_State *L, int index)
{
    void **pms, *ms;
    luaL_checktype(L, index, LUA_TUSERDATA);
    pms = (void **)luaL_checkudata(L, index, "ArkimeSession");
    if (pms == NULL) {
        luaL_argerror(L, index, lua_pushfstring(L, "ArkimeSession expected, got %s", luaL_typename(L, index)));
        return NULL;
    }
    ms = *pms;
    if (!ms)
        luaL_error(L, "null ArkimeSession");
    return ms;
}
/******************************************************************************/
// A session has one userdata, kept until the session is freed. Then it is marked invalid, so every
// copy a script kept errors instead of reading freed memory.
void molua_pushArkimeSession(lua_State *L, ArkimeSession_t *session)
{
    MoluaPlugin_t *mp = session->pluginData[molua_pluginIndex];
    if (mp && mp->sessionRef) {
        lua_rawgeti(L, LUA_REGISTRYINDEX, mp->sessionRef);
        return;
    }
    if (!mp)
        mp = session->pluginData[molua_pluginIndex] = ARKIME_TYPE_ALLOC0(MoluaPlugin_t);

    void **pms = (void **)lua_newuserdata(L, sizeof(void *));
    *pms = session;
    luaL_getmetatable(L, "ArkimeSession");
    lua_setmetatable(L, -2);
    lua_pushvalue(L, -1);
    mp->sessionRef = luaL_ref(L, LUA_REGISTRYINDEX);
}

/******************************************************************************/
LOCAL void molua_classify_cb(ArkimeSession_t *session, const uint8_t *data, int len, int which, void *uw)
{
    lua_State *L = Ls[session->thread];
    lua_getglobal(L, uw);
    molua_pushArkimeSession(L, session);
    lua_pushlstring(L, (char *)data, len);
    lua_pushinteger(L, which);
    // Packet data can make a script fail, so don't exit capture
    if (lua_pcall(L, 3, 0, 0) != 0) {
        LOG_RATE(60, "ERROR - lua classify function %s failed, skipping: %s", (char *)uw, lua_tostring(L, -1));
        lua_pop(L, 1);
    }
}


/******************************************************************************/
LOCAL int molua_parsers_cb(ArkimeSession_t *session, void *uw, const uint8_t *data, int remaining, int which)
{
    lua_State *L = Ls[session->thread];
    lua_rawgeti(L, LUA_REGISTRYINDEX, (long)uw);
    molua_pushArkimeSession(L, session);
    lua_pushlstring(L, (char *)data, remaining);
    lua_pushinteger(L, which);

    if (lua_pcall(L, 3, 1, 0) != 0) {
        // The same as a python parser, one that fails is done with the session
        LOG_RATE(60, "ERROR - lua parser function failed, unregistering: %s", lua_tostring(L, -1));
        lua_pop(L, 1);
        return -1;
    }

    // -1 unregisters the parser, > 0 is the number of bytes consumed
    int num = lua_tointeger(L, -1);
    lua_pop(L, 1);

    return num < -1 ? 0 : num;
}
/******************************************************************************/
LOCAL void molua_parsers_free_cb(ArkimeSession_t *session, void *uw)
{
    lua_State *L = Ls[session->thread];
    luaL_unref(L, LUA_REGISTRYINDEX, (long)uw);
}
/******************************************************************************/
// Parser buf support - the function, the buffer and the ArkimeParserBuf handed to lua
typedef struct {
    long                ref;    // The lua function
    long                pbRef;  // The ArkimeParserBuf userdata
    ArkimeParserBuf_t  *pb;
    ArkimeParserBuf_t **ud;     // Inside the userdata, cleared when the buffer is freed
} MoluaParserBuf_t;

/******************************************************************************/
LOCAL ArkimeParserBuf_t *checkArkimeParserBuf(lua_State *L, int index)
{
    ArkimeParserBuf_t **ppb = (ArkimeParserBuf_t **)luaL_checkudata(L, index, "ArkimeParserBuf");
    if (!*ppb)
        luaL_error(L, "ArkimeParserBuf is no longer valid");
    return *ppb;
}
/******************************************************************************/
LOCAL int molua_parsers_buf_cb(ArkimeSession_t *session, void *uw, const uint8_t *data, int len, int which)
{
    MoluaParserBuf_t *info = uw;
    lua_State *L = Ls[session->thread];

    // which can carry more than the direction, the buffer only has the two directions
    const int dir = which & 1;
    arkime_parser_buf_add(info->pb, dir, data, len);

    lua_rawgeti(L, LUA_REGISTRYINDEX, info->ref);
    molua_pushArkimeSession(L, session);
    lua_rawgeti(L, LUA_REGISTRYINDEX, info->pbRef);
    lua_pushlstring(L, (char *)info->pb->buf[dir], info->pb->len[dir]);
    lua_pushinteger(L, which);

    if (lua_pcall(L, 4, 1, 0) != 0) {
        LOG_RATE(60, "ERROR - lua parser buf function failed, unregistering: %s", lua_tostring(L, -1));
        lua_pop(L, 1);
        return -1;
    }

    // -1 unregisters the parser, > 0 is the number of bytes consumed
    int num = lua_tointeger(L, -1);
    lua_pop(L, 1);

    return num < -1 ? 0 : num;
}
/******************************************************************************/
LOCAL void molua_parsers_buf_free_cb(ArkimeSession_t *session, void *uw)
{
    MoluaParserBuf_t *info = uw;
    lua_State *L = Ls[session->thread];

    // A script might still hold the userdata
    *info->ud = NULL;
    luaL_unref(L, LUA_REGISTRYINDEX, info->ref);
    luaL_unref(L, LUA_REGISTRYINDEX, info->pbRef);
    arkime_parser_buf_free(info->pb);
    ARKIME_TYPE_FREE(MoluaParserBuf_t, info);
}
/******************************************************************************/
LOCAL int MPB_del(lua_State *L)
{
    if (lua_gettop(L) != 3 || !lua_isuserdata(L, 1) || !lua_isnumber(L, 2) || !lua_isnumber(L, 3)) {
        return luaL_error(L, "usage: <parserBuf> <which> <length>");
    }

    ArkimeParserBuf_t *pb = checkArkimeParserBuf(L, 1);
    const int which = lua_tointeger(L, 2) & 1;
    const lua_Integer del = lua_tointeger(L, 3);
    arkime_parser_buf_del(pb, which, del > INT_MAX ? INT_MAX : del < 0 ? 0 : (int)del);
    // The callback's string starts at buf, keep the remaining data there
    arkime_parser_buf_compact(pb, which);
    return 0;
}
/******************************************************************************/
LOCAL int MPB_skip(lua_State *L)
{
    if (lua_gettop(L) != 3 || !lua_isuserdata(L, 1) || !lua_isnumber(L, 2) || !lua_isnumber(L, 3)) {
        return luaL_error(L, "usage: <parserBuf> <which> <skip>");
    }

    ArkimeParserBuf_t *pb = checkArkimeParserBuf(L, 1);
    const int which = lua_tointeger(L, 2) & 1;
    // A length off the wire can be more than an int holds, which would wrap to not skipping at all
    const lua_Integer skip = lua_tointeger(L, 3);
    arkime_parser_buf_skip(pb, which, skip > INT_MAX ? INT_MAX : skip < 0 ? 0 : (int)skip);
    arkime_parser_buf_compact(pb, which);
    return 0;
}
/******************************************************************************/
LOCAL int MPB_tostring(lua_State *L)
{
    ArkimeParserBuf_t **ppb = (ArkimeParserBuf_t **)luaL_checkudata(L, 1, "ArkimeParserBuf");
    lua_pushfstring(L, "ArkimeParserBuf: %p", *ppb);
    return 1;
}
/******************************************************************************/
// What a classifier is registered with is kept for good, and the classifiers find duplicates by
// the pointer of the function name, which is their uw. One copy of each name and match, so the
// same function registered twice for the same classifier is found and runs once, and what was
// copied for a registration that is dropped as a duplicate isn't leaked.
LOCAL const void *molua_keep(const void *data, size_t len)
{
    static GHashTable *kept; // Only the first interpreter registers, while the scripts load

    if (len == 0)
        return NULL;

    if (!kept)
        kept = g_hash_table_new(g_bytes_hash, g_bytes_equal);

    GBytes *bytes = g_bytes_new(data, len);
    GBytes *found = g_hash_table_lookup(kept, bytes);
    if (found) {
        g_bytes_unref(bytes);
        bytes = found;
    } else {
        g_hash_table_add(kept, bytes);
    }
    return g_bytes_get_data(bytes, NULL);
}
/******************************************************************************/
LOCAL char *molua_keep_string(const char *str)
{
    return (char *)molua_keep(str, strlen(str) + 1);
}
/******************************************************************************/
LOCAL int MS_register_tcp_classifier(lua_State *L)
{
    if (lua_gettop(L) != 4 || !lua_isstring(L, 1) || !lua_isinteger(L, 2) || lua_type(L, 3) != LUA_TSTRING || !lua_isstring(L, 4)) {
        return luaL_error(L, "usage: <name> <offset> <match> <function>");
    }

    // The classifier looks at data + offset, so it has to be inside a packet
    if (lua_tointeger(L, 2) < 0 || lua_tointeger(L, 2) > ARKIME_PACKET_MAX_LEN || lua_rawlen(L, 3) > ARKIME_PACKET_MAX_LEN) {
        return luaL_error(L, "offset and the match length must be from 0 to 65535");
    }

    // Registering changes what every packet thread is using
    if (!molua_loading) {
        return luaL_error(L, "callbacks can only be registered at start up");
    }

    // Every interpreter checks the arguments, only the first one registers
    if (!molua_is_first(L))
        return 0;

    const char *name = molua_keep_string(lua_tostring(L, 1));
    int   offset = lua_tointeger(L, 2);
    int   match_len = lua_rawlen(L, 3);
    const uint8_t *match = molua_keep(lua_tostring(L, 3), match_len);
    char *function = molua_keep_string(lua_tostring(L, 4));

    arkime_parsers_classifier_register_tcp(name, function, offset, match, match_len, molua_classify_cb);
    return 0;
}
/******************************************************************************/
LOCAL int MS_register_udp_classifier(lua_State *L)
{
    if (lua_gettop(L) != 4 || !lua_isstring(L, 1) || !lua_isinteger(L, 2) || lua_type(L, 3) != LUA_TSTRING || !lua_isstring(L, 4)) {
        return luaL_error(L, "usage: <name> <offset> <match> <function>");
    }

    // The classifier looks at data + offset, so it has to be inside a packet
    if (lua_tointeger(L, 2) < 0 || lua_tointeger(L, 2) > ARKIME_PACKET_MAX_LEN || lua_rawlen(L, 3) > ARKIME_PACKET_MAX_LEN) {
        return luaL_error(L, "offset and the match length must be from 0 to 65535");
    }

    // Registering changes what every packet thread is using
    if (!molua_loading) {
        return luaL_error(L, "callbacks can only be registered at start up");
    }

    // Every interpreter checks the arguments, only the first one registers
    if (!molua_is_first(L))
        return 0;

    const char *name    = molua_keep_string(lua_tostring(L, 1));
    int   offset        = lua_tointeger(L, 2);
    int   match_len     = lua_rawlen(L, 3);
    const guchar *match = molua_keep(lua_tostring(L, 3), match_len);
    char *function      = molua_keep_string(lua_tostring(L, 4));

    arkime_parsers_classifier_register_udp(name, function, offset, match, match_len, molua_classify_cb);
    return 0;
}
/******************************************************************************/
LOCAL int MS_register_sctp_classifier(lua_State *L)
{
    if (lua_gettop(L) != 4 || !lua_isstring(L, 1) || !lua_isinteger(L, 2) || lua_type(L, 3) != LUA_TSTRING || !lua_isstring(L, 4)) {
        return luaL_error(L, "usage: <name> <offset> <match> <function>");
    }

    // The classifier looks at data + offset, so it has to be inside a packet
    if (lua_tointeger(L, 2) < 0 || lua_tointeger(L, 2) > ARKIME_PACKET_MAX_LEN || lua_rawlen(L, 3) > ARKIME_PACKET_MAX_LEN) {
        return luaL_error(L, "offset and the match length must be from 0 to 65535");
    }

    // Registering changes what every packet thread is using
    if (!molua_loading) {
        return luaL_error(L, "callbacks can only be registered at start up");
    }

    // Every interpreter checks the arguments, only the first one registers
    if (!molua_is_first(L))
        return 0;

    const char *name    = molua_keep_string(lua_tostring(L, 1));
    int   offset        = lua_tointeger(L, 2);
    int   match_len     = lua_rawlen(L, 3);
    const guchar *match = molua_keep(lua_tostring(L, 3), match_len);
    char *function      = molua_keep_string(lua_tostring(L, 4));

    arkime_parsers_classifier_register_sctp(name, function, offset, match, match_len, molua_classify_cb);
    return 0;
}
/******************************************************************************/
LOCAL int MS_register_sctp_protocol_classifier(lua_State *L)
{
    if (lua_gettop(L) != 3 || !lua_isstring(L, 1) || !lua_isinteger(L, 2) || !lua_isstring(L, 3)) {
        return luaL_error(L, "usage: <name> <protocol> <function>");
    }

    lua_Integer protocol = lua_tointeger(L, 2);
    if (protocol < 0 || protocol > 255) {
        return luaL_error(L, "protocol must be 0-255");
    }

    // Registering changes what every packet thread is using
    if (!molua_loading) {
        return luaL_error(L, "callbacks can only be registered at start up");
    }

    // Every interpreter checks the arguments, only the first one registers
    if (!molua_is_first(L))
        return 0;

    const char *name    = molua_keep_string(lua_tostring(L, 1));
    char *function      = molua_keep_string(lua_tostring(L, 3));

    arkime_parsers_classifier_register_sctp_protocol(name, function, protocol, molua_classify_cb);
    return 0;
}
/******************************************************************************/
LOCAL int MS_register_port_classifier(lua_State *L)
{
    if (lua_gettop(L) != 4 || !lua_isstring(L, 1) || !lua_isinteger(L, 2) || !lua_isinteger(L, 3) || !lua_isstring(L, 4)) {
        return luaL_error(L, "usage: <name> <port> <kind> <function>");
    }

    lua_Integer port = lua_tointeger(L, 2);
    if (port < 0 || port > 65535) {
        return luaL_error(L, "port must be 0-65535");
    }

    lua_Integer kind = lua_tointeger(L, 3);
    if (kind <= 0 || kind > (ARKIME_PARSERS_PORT_UDP | ARKIME_PARSERS_PORT_TCP | ARKIME_PARSERS_PORT_SCTP)) {
        return luaL_error(L, "kind must be made of the ArkimeSession.PORT_ constants");
    }

    // Registering changes what every packet thread is using
    if (!molua_loading) {
        return luaL_error(L, "callbacks can only be registered at start up");
    }

    // Every interpreter checks the arguments, only the first one registers
    if (!molua_is_first(L))
        return 0;

    const char *name    = molua_keep_string(lua_tostring(L, 1));
    char *function      = molua_keep_string(lua_tostring(L, 4));

    arkime_parsers_classifier_register_port(name, function, port, kind, molua_classify_cb);
    return 0;
}
/******************************************************************************/
LOCAL void molua_http_cb(int callback_type, ArkimeSession_t *session, const http_parser *hp, const char *at, size_t length)
{
    MoluaPlugin_t *mp = session->pluginData[molua_pluginIndex];
    lua_State *L = Ls[session->thread];
    int i;
    for (i = 0; i < callbackRefsCnt[callback_type]; i++) {
        if (mp && mp->callbackOff[callback_type] & (1U << i))
            continue;

        uint8_t isArkimeData;

        if (at) {
            molua_pushArkimeData(L, at, length);
            isArkimeData = 1;
        } else {
            lua_pushnil(L);
            isArkimeData = 0;
        }
        lua_getglobal(L, callbackRefs[callback_type][i]);
        molua_pushArkimeSession(L, session);
        lua_pushvalue(L, -3);
        lua_pushinteger(L, hp->type == HTTP_REQUEST ? 0 : 1);

        // On error turn the callback off for this session, the error is left where the result would be
        int num = -1;
        if (lua_pcall(L, 3, 1, 0) != 0)
            LOG_RATE(60, "ERROR - lua http callback %s type %d failed, skipping for session: %s", callbackRefs[callback_type][i], callback_type, lua_tostring(L, -1));
        else
            num = lua_tointeger(L, -1);
        if (num == -1) {
            if (!mp) {
                mp = session->pluginData[molua_pluginIndex] = ARKIME_TYPE_ALLOC0(MoluaPlugin_t);
            }
            mp->callbackOff[callback_type] |= (1U << i);
        }
        if (isArkimeData) {
            MD_markInvalid(L, -2);
        }
        lua_pop(L, 2);
    }
}
/******************************************************************************/
LOCAL void molua_http_on_body_cb(ArkimeSession_t *session, http_parser *hp, const char *at, size_t length)
{
    MoluaPlugin_t *mp = session->pluginData[molua_pluginIndex];
    lua_State *L = Ls[session->thread];
    int i;
    for (i = 0; i < callbackRefsCnt[MOLUA_REF_HTTP]; i++) {
        if (mp && mp->callbackOff[MOLUA_REF_HTTP] & (1U << i))
            continue;

        molua_pushArkimeData(L, at, length);
        lua_getglobal(L, callbackRefs[MOLUA_REF_HTTP][i]);
        molua_pushArkimeSession(L, session);
        lua_pushvalue(L, -3);
        lua_pushinteger(L, hp->type == HTTP_REQUEST ? 0 : 1);

        int num = -1;
        if (lua_pcall(L, 3, 1, 0) != 0)
            LOG_RATE(60, "ERROR - lua http body callback %s failed, skipping for session: %s", callbackRefs[MOLUA_REF_HTTP][i], lua_tostring(L, -1));
        else
            num = lua_tointeger(L, -1);
        if (num == -1) {
            if (!mp) {
                mp = session->pluginData[molua_pluginIndex] = ARKIME_TYPE_ALLOC0(MoluaPlugin_t);
            }
            mp->callbackOff[MOLUA_REF_HTTP] |= (1U << i);
        }
        MD_markInvalid(L, -2);
        lua_pop(L, 2);
    }

    // We have two ways of doing this callback
    molua_http_cb(MOLUA_REF_HTTP_BODY, session, hp, at, length);
}
/******************************************************************************/
LOCAL void molua_http_on_message_begin(ArkimeSession_t *session, http_parser *hp)
{
    if (hp->type == HTTP_REQUEST) {
        molua_http_cb(MOLUA_REF_HTTP_MESSAGE_BEGIN, session, hp,
                      http_method_strings[hp->method], strlen(http_method_strings[hp->method]));
    } else {
        molua_http_cb(MOLUA_REF_HTTP_MESSAGE_BEGIN, session, hp, NULL, 0);
    }
}
/******************************************************************************/
LOCAL void handle_missing_message_begin(ArkimeSession_t *session, http_parser *hp)
{
    MoluaPlugin_t *mp = session->pluginData[molua_pluginIndex];
    if (!mp || !mp->done_message_begin[hp->type]) {
        if (!mp) {
            mp = session->pluginData[molua_pluginIndex] = ARKIME_TYPE_ALLOC0(MoluaPlugin_t);
        }
        mp->done_message_begin[hp->type] = 1;
        molua_http_on_message_begin(session, hp);
    }
}
/******************************************************************************/
LOCAL void molua_http_on_url(ArkimeSession_t *session, http_parser *hp, const char *at, size_t length)
{
    handle_missing_message_begin(session, hp);
    molua_http_cb(MOLUA_REF_HTTP_URL, session, hp, at, length);
}
/******************************************************************************/
LOCAL void molua_http_on_header_field_raw(ArkimeSession_t *session, http_parser *hp, const char *at, size_t length)
{
    handle_missing_message_begin(session, hp);
    molua_http_cb(MOLUA_REF_HTTP_HEADER_FIELD_RAW, session, hp, at, length);
}
/******************************************************************************/
LOCAL void molua_http_on_header_field(ArkimeSession_t *session, http_parser *hp, const char *at, size_t length)
{
    handle_missing_message_begin(session, hp);
    molua_http_cb(MOLUA_REF_HTTP_HEADER_FIELD, session, hp, at, length);
}
/******************************************************************************/
LOCAL void molua_http_on_header_value(ArkimeSession_t *session, http_parser *hp, const char *at, size_t length)
{
    molua_http_cb(MOLUA_REF_HTTP_HEADER_VALUE, session, hp, at, length);
}
/******************************************************************************/
LOCAL void molua_http_on_headers_complete(ArkimeSession_t *session, http_parser *hp)
{
    handle_missing_message_begin(session, hp);
    molua_http_cb(MOLUA_REF_HTTP_HEADERS_COMPLETE, session, hp, NULL, 0);
}
/******************************************************************************/
LOCAL void molua_http_on_message_complete(ArkimeSession_t *session, http_parser *hp)
{
    handle_missing_message_begin(session, hp);
    molua_http_cb(MOLUA_REF_HTTP_MESSAGE_COMPLETE, session, hp, NULL, 0);

    // Allow MESSAGE_BEGIN to fire again for the next message (keep-alive)
    MoluaPlugin_t *mp = session->pluginData[molua_pluginIndex];
    if (mp)
        mp->done_message_begin[hp->type] = 0;
}
/******************************************************************************/
LOCAL void MS_register_all_http_cbs()
{
    static char http_cbs_registered;

    if (!http_cbs_registered) {
        http_cbs_registered = 1;
        arkime_plugins_set_http_ext_cb("lua",
                                       NULL,
                                       molua_http_on_url,
                                       molua_http_on_header_field,
                                       molua_http_on_header_field_raw,
                                       molua_http_on_header_value,
                                       molua_http_on_headers_complete,
                                       molua_http_on_body_cb,
                                       molua_http_on_message_complete);
    }
}
/******************************************************************************/
LOCAL int MS_register_http_cb(lua_State *L)
{
    if (lua_gettop(L) != 2 || !lua_isnumber(L, 1) || !lua_isstring(L, 2)) {
        return luaL_error(L, "usage: <cb_type> <function name>");
    }

    int num = lua_tointeger(L, 1);
    if (num < MOLUA_REF_HTTP_CB_FIRST || num > MOLUA_REF_HTTP_CB_LAST) {
        return luaL_error(L, "invalid callback type");
    }

    // Registering changes what every packet thread is using
    if (!molua_loading) {
        return luaL_error(L, "callbacks can only be registered at start up");
    }

    // Every interpreter checks the arguments, only the first one registers
    if (!molua_is_first(L))
        return 0;

    MS_register_all_http_cbs();

    if (callbackRefsCnt[num] < MOLUA_REF_MAX_CNT) {
        lua_pushvalue(L, 2);
        callbackRefs[num][callbackRefsCnt[num]++] = g_strdup(lua_tostring(L, 2));
    } else {
        return luaL_error(L, "Can't have more than %d callbacks of this type", MOLUA_REF_MAX_CNT);
    }

    return 0;
}
/******************************************************************************/
LOCAL int MS_register_body_feed(lua_State *L)
{
    if (lua_gettop(L) != 2 || !lua_isstring(L, 1) || !lua_isstring(L, 2)) {
        return luaL_error(L, "usage: <type> <functionName>");
    }

    const char *type = lua_tostring(L, 1);

    if (strcmp(type, "http") != 0) {
        return luaL_error(L, "Unknown type: %s", type);
    }

    // Registering changes what every packet thread is using
    if (!molua_loading) {
        return luaL_error(L, "callbacks can only be registered at start up");
    }

    // Every interpreter checks the arguments, only the first one registers
    if (!molua_is_first(L))
        return 0;

    MS_register_all_http_cbs();
    if (callbackRefsCnt[MOLUA_REF_HTTP] < MOLUA_REF_MAX_CNT) {
        callbackRefs[MOLUA_REF_HTTP][callbackRefsCnt[MOLUA_REF_HTTP]++] = g_strdup(lua_tostring(L, 2));
    } else {
        return luaL_error(L, "Can't have more than %d %s callbacks", MOLUA_REF_MAX_CNT, type);
    }

    return 0;
}
/******************************************************************************/
LOCAL void molua_pre_save(ArkimeSession_t *session, int final)
{
    const MoluaPlugin_t *mp = session->pluginData[molua_pluginIndex];
    lua_State *L = Ls[session->thread];
    int i;
    for (i = 0; i < callbackRefsCnt[MOLUA_REF_PRE_SAVE]; i++) {
        if (mp && mp->callbackOff[MOLUA_REF_PRE_SAVE] & (1U << i))
            continue;

        lua_getglobal(L, callbackRefs[MOLUA_REF_PRE_SAVE][i]);
        molua_pushArkimeSession(L, session);
        lua_pushboolean(L, final);

        if (lua_pcall(L, 2, 0, 0) != 0) {
            LOG_RATE(60, "ERROR - lua pre save callback %s failed, skipping: %s", callbackRefs[MOLUA_REF_PRE_SAVE][i], lua_tostring(L, -1));
            lua_pop(L, 1);
        }
    }
}
/******************************************************************************/
LOCAL void molua_save(ArkimeSession_t *session, int final)
{
    MoluaPlugin_t *mp = session->pluginData[molua_pluginIndex];
    lua_State *L = Ls[session->thread];
    int i;
    for (i = 0; i < callbackRefsCnt[MOLUA_REF_SAVE]; i++) {
        if (mp && mp->callbackOff[MOLUA_REF_SAVE] & (1U << i))
            continue;

        lua_getglobal(L, callbackRefs[MOLUA_REF_SAVE][i]);
        molua_pushArkimeSession(L, session);
        lua_pushboolean(L, final);

        // After the final save callbacks the session is freed, so incr_outstanding is refused
        ArkimeSession_t *const wasFinalSave = molua_finalSaveSession;
        if (final)
            molua_finalSaveSession = session;
        if (lua_pcall(L, 2, 0, 0) != 0) {
            LOG_RATE(60, "ERROR - lua save callback %s failed, skipping: %s", callbackRefs[MOLUA_REF_SAVE][i], lua_tostring(L, -1));
            lua_pop(L, 1);
        }
        molua_finalSaveSession = wasFinalSave;
    }

    mp = session->pluginData[molua_pluginIndex];

    if (final && mp) {
        if (mp->table) {
            luaL_unref(L, LUA_REGISTRYINDEX, mp->table);
        }
        if (mp->sessionRef) {
            lua_rawgeti(L, LUA_REGISTRYINDEX, mp->sessionRef);
            *(void **)lua_touserdata(L, -1) = NULL;
            lua_pop(L, 1);
            luaL_unref(L, LUA_REGISTRYINDEX, mp->sessionRef);
        }
        ARKIME_TYPE_FREE(MoluaPlugin_t, mp);
        session->pluginData[molua_pluginIndex] = 0;
    }
}
/******************************************************************************/
LOCAL void MS_register_all_save_cbs()
{
    static char save_cbs_registered;

    if (!save_cbs_registered) {
        save_cbs_registered = 1;
        arkime_plugins_set_cb("lua",
                              NULL,
                              NULL,
                              NULL,
                              molua_pre_save,
                              molua_save,
                              NULL,
                              NULL,
                              NULL);
    }
}
/******************************************************************************/
LOCAL int MS_register_save_cb(lua_State *L)
{
    if (lua_gettop(L) != 1 || !lua_isstring(L, 1)) {
        return luaL_error(L, "usage: <function name>");
    }

    // Registering changes what every packet thread is using
    if (!molua_loading) {
        return luaL_error(L, "callbacks can only be registered at start up");
    }

    // Every interpreter checks the arguments, only the first one registers
    if (!molua_is_first(L))
        return 0;

    MS_register_all_save_cbs();

    if (callbackRefsCnt[MOLUA_REF_SAVE] < MOLUA_REF_MAX_CNT) {
        lua_pushvalue(L, 1);
        callbackRefs[MOLUA_REF_SAVE][callbackRefsCnt[MOLUA_REF_SAVE]++] = g_strdup(lua_tostring(L, 1));
    } else {
        return luaL_error(L, "Can't have more than %d callbacks of this type", MOLUA_REF_MAX_CNT);
    }

    return 0;
}
/******************************************************************************/
LOCAL int MS_register_pre_save_cb(lua_State *L)
{
    if (lua_gettop(L) != 1 || !lua_isstring(L, 1)) {
        return luaL_error(L, "usage: <function name>");
    }

    // Registering changes what every packet thread is using
    if (!molua_loading) {
        return luaL_error(L, "callbacks can only be registered at start up");
    }

    // Every interpreter checks the arguments, only the first one registers
    if (!molua_is_first(L))
        return 0;

    MS_register_all_save_cbs();

    if (callbackRefsCnt[MOLUA_REF_PRE_SAVE] < MOLUA_REF_MAX_CNT) {
        lua_pushvalue(L, 1);
        callbackRefs[MOLUA_REF_PRE_SAVE][callbackRefsCnt[MOLUA_REF_PRE_SAVE]++] = g_strdup(lua_tostring(L, 1));
    } else {
        return luaL_error(L, "Can't have more than %d callbacks of this type", MOLUA_REF_MAX_CNT);
    }

    return 0;
}
/******************************************************************************/
LOCAL int MS_register_parser(lua_State *L)
{
    if (lua_gettop(L) != 2 || !lua_isuserdata(L, 1) || !lua_isfunction(L, 2)) {
        return luaL_error(L, "usage: <session> <function>");
    }

    ArkimeSession_t *session = checkArkimeSession(L, 1);
    long ref = luaL_ref(L, LUA_REGISTRYINDEX);

    arkime_parsers_register2(session, molua_parsers_cb, (void *)ref, molua_parsers_free_cb, NULL);

    return 0;
}
/******************************************************************************/
LOCAL int MS_register_parser_buf(lua_State *L)
{
    if (lua_gettop(L) != 2 || !lua_isuserdata(L, 1) || !lua_isfunction(L, 2)) {
        return luaL_error(L, "usage: <session> <function>");
    }

    ArkimeSession_t *session = checkArkimeSession(L, 1);

    MoluaParserBuf_t *info = ARKIME_TYPE_ALLOC0(MoluaParserBuf_t);
    info->ref = luaL_ref(L, LUA_REGISTRYINDEX);
    info->pb = arkime_parser_buf_create();

    info->ud = (ArkimeParserBuf_t **)lua_newuserdata(L, sizeof(ArkimeParserBuf_t *));
    *info->ud = info->pb;
    luaL_getmetatable(L, "ArkimeParserBuf");
    lua_setmetatable(L, -2);
    info->pbRef = luaL_ref(L, LUA_REGISTRYINDEX);

    arkime_parsers_register2(session, molua_parsers_buf_cb, info, molua_parsers_buf_free_cb, NULL);

    return 0;
}
/******************************************************************************/
LOCAL int MS_add_tag(lua_State *L)
{
    if (lua_gettop(L) != 2 || !lua_isuserdata(L, 1) || !lua_isstring(L, 2)) {
        return luaL_error(L, "usage: <session> <tag>");
    }

    ArkimeSession_t *session = checkArkimeSession(L, 1);
    const char      *tag     = lua_tostring(L, 2);
    arkime_session_add_tag(session, tag);

    return 0;
}
/******************************************************************************/
LOCAL int MS_incr_outstanding(lua_State *L)
{
    if (lua_gettop(L) != 1 || !lua_isuserdata(L, 1)) {
        return luaL_error(L, "usage: <session>");
    }

    ArkimeSession_t *session = checkArkimeSession(L, 1);

    // A save callback is too late, the session is freed as soon as the save callbacks return
    if (session == molua_finalSaveSession)
        return luaL_error(L, "the session is already being saved, use incr_outstanding in a pre save callback or earlier");
    arkime_session_incr_outstanding(session);

    return 0;
}
/******************************************************************************/
LOCAL int MS_decr_outstanding(lua_State *L)
{
    if (lua_gettop(L) != 1 || !lua_isuserdata(L, 1)) {
        return luaL_error(L, "usage: <session>");
    }

    ArkimeSession_t *session = checkArkimeSession(L, 1);

    // The count would wrap and the session would never be saved
    if (session->outstandingQueries == 0)
        return luaL_error(L, "decr_outstanding without an incr_outstanding");

    // This saves and frees the session when it was the last thing the save was waiting for,
    // the final save marks the session object invalid
    arkime_session_decr_outstanding(session);

    return 0;
}
/******************************************************************************/
LOCAL int MS_add_protocol(lua_State *L)
{
    if (lua_gettop(L) != 2 || !lua_isuserdata(L, 1) || !lua_isstring(L, 2)) {
        return luaL_error(L, "usage: <session> <protocol>");
    }

    ArkimeSession_t *session = checkArkimeSession(L, 1);
    arkime_session_add_protocol(session, lua_tostring(L, 2));

    return 0;
}
/******************************************************************************/
LOCAL int MS_confirm_protocol(lua_State *L)
{
    if (lua_gettop(L) != 2 || !lua_isuserdata(L, 1) || !lua_isstring(L, 2)) {
        return luaL_error(L, "usage: <session> <protocol>");
    }

    ArkimeSession_t *session = checkArkimeSession(L, 1);
    arkime_session_confirm_protocol(session, lua_tostring(L, 2));

    return 0;
}
/******************************************************************************/
LOCAL int MS_has_protocol(lua_State *L)
{
    if (lua_gettop(L) != 2 || !lua_isuserdata(L, 1) || !lua_isstring(L, 2)) {
        return luaL_error(L, "usage: <session> <protocol>");
    }

    ArkimeSession_t *session = checkArkimeSession(L, 1);
    gboolean result = arkime_session_has_protocol(session, lua_tostring(L, 2));

    lua_pushboolean(L, result);
    return 1;
}
/******************************************************************************/
LOCAL int MS_add_string(lua_State *L)
{
    if (config.debug > 2)
        molua_stackDump(L);

    if (lua_gettop(L) != 3 || !lua_isuserdata(L, 1) || !(lua_isstring(L, 2) || lua_isinteger(L, 2)) || !lua_isstring(L, 3)) {
        return luaL_error(L, "usage: <session> <field string or field num(faster)> <string>");
    }

    ArkimeSession_t *session = checkArkimeSession(L, 1);
    const char      *string  = lua_tostring(L, 3);
    int              len     = lua_rawlen(L, 3);
    int              pos;
    if (lua_isinteger(L, 2)) {
        pos = lua_tointeger(L, 2);
    } else {
        pos = arkime_field_by_exp_ignore_error(lua_tostring(L, 2));
    }
    gboolean result;
    if (pos < 0 || pos >= ARKIME_FIELDS_MAX || !config.fields[pos]) {
        lua_pushboolean(L, FALSE);
        return 1;
    }
    // The add exits capture when the field is the wrong kind
    if (!ARKIME_FIELD_TYPE_IS_STR(config.fields[pos]->type))
        return luaL_error(L, "add_string: field %s isn't a string field", config.fields[pos]->expression);
    result = arkime_field_string_add(pos, session, string, len, TRUE) != NULL;
    lua_pushboolean(L, result);

    return 1;
}
/******************************************************************************/
LOCAL int MS_add_int(lua_State *L)
{
    if (config.debug > 2)
        molua_stackDump(L);

    if (lua_gettop(L) != 3 || !lua_isuserdata(L, 1) || !(lua_isstring(L, 2) || lua_isinteger(L, 2)) || !lua_isinteger(L, 3)) {
        return luaL_error(L, "usage: <session> <field string or field num(faster)> <integer>");
    }

    ArkimeSession_t *session = checkArkimeSession(L, 1);
    int              value   = lua_tointeger(L, 3);
    int              pos;
    if (lua_isinteger(L, 2)) {
        pos = lua_tointeger(L, 2);
    } else {
        pos = arkime_field_by_exp_ignore_error(lua_tostring(L, 2));
    }
    gboolean result;
    if (pos < 0 || pos >= ARKIME_FIELDS_MAX || !config.fields[pos]) {
        lua_pushboolean(L, FALSE);
        return 1;
    }
    // The add exits capture when the field is the wrong kind
    if (!ARKIME_FIELD_TYPE_IS_INT(config.fields[pos]->type))
        return luaL_error(L, "add_int: field %s isn't an integer field", config.fields[pos]->expression);
    result = arkime_field_int_add(pos, session, value);
    lua_pushboolean(L, result);

    return 1;
}
/******************************************************************************/
LOCAL int MSP_get_addr1(lua_State *L)
{
    ArkimeSession_t *session = checkArkimeSession(L, 1);

    char addrbuf[INET6_ADDRSTRLEN];
    const char *result;
    if (ARKIME_SESSION_IS_v6(session)) {
        result = inet_ntop(AF_INET6, &session->addr1, addrbuf, INET6_ADDRSTRLEN);
    } else {
        result = inet_ntop(AF_INET, &ARKIME_V6_TO_V4(session->addr1), addrbuf, INET6_ADDRSTRLEN);
    }
    if (!result) {
        return luaL_error(L, "Failed to convert IP address to text");
    }
    lua_pushstring(L, result);
    return 1;
}
/******************************************************************************/
LOCAL int MSP_get_port1(lua_State *L)
{
    ArkimeSession_t *session = checkArkimeSession(L, 1);
    lua_pushinteger(L, session->port1);
    return 1;
}
/******************************************************************************/
LOCAL int MSP_get_addr2(lua_State *L)
{
    ArkimeSession_t *session = checkArkimeSession(L, 1);

    char addrbuf[INET6_ADDRSTRLEN];
    const char *result;
    if (ARKIME_SESSION_IS_v6(session)) {
        result = inet_ntop(AF_INET6, &session->addr2, addrbuf, INET6_ADDRSTRLEN);
    } else {
        result = inet_ntop(AF_INET, &ARKIME_V6_TO_V4(session->addr2), addrbuf, INET6_ADDRSTRLEN);
    }
    if (!result) {
        return luaL_error(L, "Failed to convert IP address to text");
    }
    lua_pushstring(L, result);
    return 1;
}
/******************************************************************************/
LOCAL int MSP_get_port2(lua_State *L)
{
    ArkimeSession_t *session = checkArkimeSession(L, 1);
    lua_pushinteger(L, session->port2);
    return 1;
}
/******************************************************************************/
LOCAL void MS_push_ip(lua_State *L, const struct in6_addr *ip)
{
    char addrbuf[INET6_ADDRSTRLEN];

    if (IN6_IS_ADDR_V4MAPPED(ip)) {
        inet_ntop(AF_INET, &ARKIME_V6_TO_V4(*ip), addrbuf, INET6_ADDRSTRLEN);
    } else {
        inet_ntop(AF_INET6, ip, addrbuf, INET6_ADDRSTRLEN);
    }
    lua_pushstring(L, addrbuf);
}
/******************************************************************************/
LOCAL int MS_get_internal(lua_State *L, ArkimeSession_t *session, int pos)
{
    void *value = config.fields[pos]->getCb(session, pos);

    // An int is returned in the pointer itself, so 0 is a value
    if (config.fields[pos]->type == ARKIME_FIELD_TYPE_INT) {
        lua_pushinteger(L, (long)value);
        return 1;
    }

    if (!value) {
        lua_pushnil(L);
        return 1;
    }

    guint          i;
    GHashTableIter iter;
    gpointer       ikey;

    switch (config.fields[pos]->type) {
    case ARKIME_FIELD_TYPE_IP:
        MS_push_ip(L, value);
        break;
    case ARKIME_FIELD_TYPE_STR:
        lua_pushstring(L, value);
        break;
    case ARKIME_FIELD_TYPE_STR_ARRAY:
        lua_newtable(L);
        for (i = 0; i < ((GPtrArray *)value)->len; i++) {
            lua_pushstring(L, g_ptr_array_index((GPtrArray *)value, i));
            lua_rawseti(L, -2, i + 1);
        }
        break;
    case ARKIME_FIELD_TYPE_STR_GHASH:
        i = 0;
        lua_newtable(L);
        g_hash_table_iter_init(&iter, value);
        while (g_hash_table_iter_next(&iter, &ikey, NULL)) {
            lua_pushstring(L, ikey);
            lua_rawseti(L, -2, ++i);
        }
        break;
    default:
        lua_pushnil(L);
        break;
    }

    return 1;
}
/******************************************************************************/
LOCAL int MS_get(lua_State *L)
{
    if (config.debug > 2)
        molua_stackDump(L);

    if (lua_gettop(L) != 2 || !lua_isuserdata(L, 1) || !(lua_isstring(L, 2) || lua_isinteger(L, 2))) {
        return luaL_error(L, "usage: <session> <field string or field num(faster)>");
    }

    ArkimeSession_t *session = checkArkimeSession(L, 1);
    int              pos;
    if (lua_isinteger(L, 2)) {
        pos = lua_tointeger(L, 2);
    } else {
        const char *exp = lua_tostring(L, 2);

        // Not a field capture defines, the value lives in the session itself
        if (strcmp(exp, "ip.protocol") == 0) {
            lua_pushinteger(L, session->ipProtocol);
            return 1;
        }

        pos = arkime_field_by_exp_ignore_error(exp);
    }

    // Internal fields, such as ip.src or tcpflags.syn, are read from the session with a callback
    if (pos >= config.minInternalField && pos < ARKIME_FIELDS_MAX && config.fields[pos] && config.fields[pos]->getCb)
        return MS_get_internal(L, session, pos);

    if (pos < 0 || pos >= session->maxFields || !session->fields[pos] || !config.fields[pos]) {
        lua_pushnil(L);
        return 1;
    }

    guint                  i;
    ArkimeField_t         *field = session->fields[pos];
    ArkimeString_t        *hstring;
    ArkimeInt_t           *hint;
    const ArkimeStringHashStd_t *shash;
    const ArkimeIntHashStd_t    *ihash;
    GHashTable            *ghash;
    GHashTableIter         iter;
    gpointer               ikey;
    switch (config.fields[pos]->type) {
    case ARKIME_FIELD_TYPE_INT:
        lua_pushinteger(L, field->i);
        break;
    case ARKIME_FIELD_TYPE_INT_ARRAY:
    case ARKIME_FIELD_TYPE_INT_ARRAY_UNIQUE:
        lua_newtable(L);
        for (i = 0; i < field->iarray->len; i++) {
            lua_pushinteger(L, g_array_index(field->iarray, uint32_t, i));
            lua_rawseti(L, -2, i + 1);
        }
        break;
    case ARKIME_FIELD_TYPE_FLOAT:
        lua_pushnumber(L, field->f);
        break;
    case ARKIME_FIELD_TYPE_FLOAT_ARRAY:
        lua_newtable(L);
        for (i = 0; i < field->farray->len; i++) {
            lua_pushnumber(L, g_array_index(field->farray, float, i));
            lua_rawseti(L, -2, i + 1);
        }
        break;
    case ARKIME_FIELD_TYPE_FLOAT_GHASH:
        ghash = field->ghash;
        i = 0;
        lua_newtable(L);
        g_hash_table_iter_init(&iter, ghash);
        while (g_hash_table_iter_next(&iter, &ikey, NULL)) {
            lua_pushnumber(L, POINTER_TO_FLOAT(ikey));
            lua_rawseti(L, -2, ++i);
        }
        break;
    case ARKIME_FIELD_TYPE_INT_HASH:
        ihash = field->ihash;
        i = 0;
        lua_newtable(L);
        HASH_FORALL2(i_, *ihash, hint) {
            lua_pushinteger(L, i + 1);
            lua_pushinteger(L, hint->i_hash);
            lua_settable(L, -3);
            i++;
        }
        break;
    case ARKIME_FIELD_TYPE_INT_GHASH:
        ghash = field->ghash;
        i = 0;
        lua_newtable(L);
        g_hash_table_iter_init(&iter, ghash);
        while (g_hash_table_iter_next(&iter, &ikey, NULL)) {
            lua_pushinteger(L, i + 1);
            lua_pushinteger(L, (unsigned int)(long)ikey);
            lua_settable(L, -3);
            i++;
        }
        break;
    case ARKIME_FIELD_TYPE_STR:
        lua_pushstring(L, field->str);
        break;
    case ARKIME_FIELD_TYPE_STR_ARRAY:
        lua_newtable(L);
        for (i = 0; i < field->sarray->len; i++) {
            lua_pushinteger(L, i + 1);
            lua_pushstring(L, g_ptr_array_index(field->sarray, i));
            lua_settable(L, -3);
        }
        break;
    case ARKIME_FIELD_TYPE_STR_HASH:
        shash = field->shash;
        i = 0;
        lua_newtable(L);
        HASH_FORALL2(s_, *shash, hstring) {
            lua_pushinteger(L, i + 1);
            lua_pushstring(L, hstring->str);
            lua_settable(L, -3);
            i++;
        }
        break;
    case ARKIME_FIELD_TYPE_STR_GHASH:
        ghash = field->ghash;
        i = 0;
        lua_newtable(L);
        g_hash_table_iter_init(&iter, ghash);
        while (g_hash_table_iter_next(&iter, &ikey, NULL)) {
            lua_pushinteger(L, i + 1);
            lua_pushstring(L, ikey);
            lua_settable(L, -3);
            i++;
        }
        break;
    case ARKIME_FIELD_TYPE_IP:
        MS_push_ip(L, field->ip);
        break;
    case ARKIME_FIELD_TYPE_IP_GHASH:
        ghash = field->ghash;
        i = 0;
        lua_newtable(L);
        g_hash_table_iter_init(&iter, ghash);
        while (g_hash_table_iter_next(&iter, &ikey, NULL)) {
            lua_pushinteger(L, i + 1);
            MS_push_ip(L, ikey);
            lua_settable(L, -3);
            i++;
        }
        break;
    default:
        // Unsupported
        lua_pushnil(L);
        break;
    }

    return 1;
}
/******************************************************************************/
LOCAL int molua_which(lua_State *L, int index)
{
    const char *which = luaL_checkstring(L, index);
    if (strcmp(which, "src") == 0)
        return 0;
    if (strcmp(which, "dst") == 0)
        return 1;
    return luaL_error(L, "which must be \"src\" or \"dst\"");
}
/******************************************************************************/
// session:in_nets(nets from Arkime.nets, "src" or "dst")
LOCAL int MS_in_nets(lua_State *L)
{
    const ArkimeSession_t *session = checkArkimeSession(L, 1);
    luaL_argcheck(L, lua_islightuserdata(L, 2), 2, "not from Arkime.nets");
    const ArkimeNets_t    *nets = lua_touserdata(L, 2);
    const int              which = molua_which(L, 3);
    lua_pushboolean(L, arkime_nets_has(nets, which ? &session->addr2 : &session->addr1));
    return 1;
}
/******************************************************************************/
// One evidence value from the table at the top of the stack
LOCAL void molua_evidence_value(lua_State *L, ArkimeDetectionEvidence_t *ev, const char *key)
{
    switch (lua_type(L, -1)) {
    case LUA_TBOOLEAN:
        arkime_detection_evidence_bool(ev, key, lua_toboolean(L, -1));
        break;
    case LUA_TNUMBER:
        if (lua_isinteger(L, -1))
            arkime_detection_evidence_int(ev, key, lua_tointeger(L, -1));
        else
            arkime_detection_evidence_double(ev, key, lua_tonumber(L, -1));
        break;
    case LUA_TSTRING: {
        size_t      len;
        const char *str = lua_tolstring(L, -1, &len);
        arkime_detection_evidence_str(ev, key, str, len);
        break;
    }
    case LUA_TTABLE: {
        const int    t = lua_gettop(L);
        // A __len can return anything, a negative count would pop the caller's stack
        const int    n = CLAMP(luaL_len(L, t), 0, 64);
        gboolean     ints = n > 0;
        for (int i = 1; i <= n; i++) {
            lua_geti(L, t, i);
            if (!lua_isinteger(L, -1))
                ints = FALSE;
            lua_pop(L, 1);
        }
        if (ints) {
            int64_t nums[64];
            for (int i = 1; i <= n; i++) {
                lua_geti(L, t, i);
                nums[i - 1] = lua_tointeger(L, -1);
                lua_pop(L, 1);
            }
            arkime_detection_evidence_int_array(ev, key, nums, n);
        } else {
            const char *strs[64];
            int         lens[64];
            luaL_checkstack(L, n + 2, "evidence list");
            for (int i = 1; i <= n; i++) {
                lua_geti(L, t, i);
                size_t len;
                strs[i - 1] = luaL_tolstring(L, -1, &len);
                lens[i - 1] = len;
                // The strings stay on the stack until the evidence is built
                lua_remove(L, -2);
            }
            arkime_detection_evidence_str_array(ev, key, strs, lens, n);
            lua_pop(L, n);
        }
        break;
    }
    default:
        break;
    }
}
/******************************************************************************/
LOCAL int molua_key_cmp(const void *a, const void *b)
{
    return strcmp(*(const char **)a, *(const char **)b);
}
/******************************************************************************/
// session:detect(rule from Arkime.detection_define, message, evidence table, identifier)
LOCAL int MS_count(lua_State *L)
{
    ArkimeSession_t *session = checkArkimeSession(L, 1);
    const int        counter = luaL_checkinteger(L, 2);
    size_t           keyLen;
    const char      *key = luaL_checklstring(L, 3, &keyLen);
    lua_pushinteger(L, arkime_counter_add(counter, session, key, keyLen, luaL_optinteger(L, 4, 1)));
    return 1;
}
/******************************************************************************/
LOCAL int MS_count_unique(lua_State *L)
{
    ArkimeSession_t *session = checkArkimeSession(L, 1);
    const int        counter = luaL_checkinteger(L, 2);
    size_t           keyLen, valueLen;
    const char      *key = luaL_checklstring(L, 3, &keyLen);
    const char      *value = luaL_checklstring(L, 4, &valueLen);
    lua_pushinteger(L, arkime_counter_add_unique(counter, session, key, keyLen, value, valueLen));
    return 1;
}
/******************************************************************************/
LOCAL int MS_detect(lua_State *L)
{
    ArkimeSession_t *session = checkArkimeSession(L, 1);
    const int        rule = luaL_checkinteger(L, 2);
    size_t           msgLen = 0, identifierLen = 0;
    const char      *msg = luaL_optlstring(L, 3, NULL, &msgLen);
    const char      *identifier = luaL_optlstring(L, 5, NULL, &identifierLen);

    if (rule < 0 || rule >= arkime_detection_rule_count())
        return luaL_error(L, "Not a rule from Arkime.detection_define");

    ArkimeDetectionEvidence_t  ev;
    ArkimeDetectionEvidence_t *evp = NULL;
    if (lua_type(L, 4) == LUA_TTABLE) {
        // Sorted keys, the evidence is the same each time
        const char *keys[64];
        int         nkeys = 0;
        lua_pushnil(L);
        while (nkeys < 64 && lua_next(L, 4)) {
            if (lua_type(L, -2) == LUA_TSTRING)
                keys[nkeys++] = lua_tostring(L, -2);
            lua_pop(L, 1);
        }
        if (nkeys == 64)
            lua_pop(L, 1);
        qsort(keys, nkeys, sizeof(keys[0]), molua_key_cmp);

        arkime_detection_evidence_init(&ev);
        for (int i = 0; i < nkeys; i++) {
            lua_getfield(L, 4, keys[i]);
            molua_evidence_value(L, &ev, keys[i]);
            lua_pop(L, 1);
        }
        evp = &ev;
    } else if (!lua_isnoneornil(L, 4)) {
        return luaL_error(L, "evidence must be a table");
    }

    lua_pushboolean(L, arkime_detection_add(session, rule, msg, msgLen, evp, identifier, identifierLen));
    return 1;
}
/******************************************************************************/
LOCAL int MS_tostring(lua_State *L)
{
    ArkimeSession_t *session = checkArkimeSession(L, 1);
    lua_pushfstring(L, "ArkimeSession: %p", session);
    return 1;
}

/******************************************************************************/
LOCAL int MS_table(lua_State *L)
{
    ArkimeSession_t *session = checkArkimeSession(L, 1);
    MoluaPlugin_t *mp = session->pluginData[molua_pluginIndex];
    if (!mp) {
        mp = session->pluginData[molua_pluginIndex] = ARKIME_TYPE_ALLOC0(MoluaPlugin_t);
    }

    if (!mp->table) {
        lua_newtable(L);
        mp->table = luaL_ref(L, LUA_REGISTRYINDEX);
    }
    lua_rawgeti(L, LUA_REGISTRYINDEX, mp->table);
    return 1;
}
/******************************************************************************/
LOCAL int MSP_get_protocol(lua_State *L)
{
    const ArkimeSession_t *session = checkArkimeSession(L, 1);
    char pnum[16];
    const char *protocol = pnum;
    switch (session->ipProtocol) {
    case 1:
        protocol = "icmp";
        break;
    case 6:
        protocol = "tcp";
        break;
    case 17:
        protocol = "udp";
        break;
    case 58:
        protocol = "icmpv6";
        break;
    case 132:
        protocol = "sctp";
        break;
    default:
        snprintf(pnum, sizeof(pnum), "%d", session->ipProtocol);
        break;
    }
    lua_pushstring(L, protocol);
    return 1;
}
/******************************************************************************/
LOCAL int MSP__index(lua_State *L)
{
    static const struct luaL_Reg methods[] = {
        {"__tostring",       MS_tostring},
        {"register_parser",  MS_register_parser},
        {"register_parser_buf", MS_register_parser_buf},
        {"add_tag",          MS_add_tag},
        {"add_protocol",     MS_add_protocol},
        {"confirm_protocol", MS_confirm_protocol},
        {"has_protocol",     MS_has_protocol},
        {"add_int",          MS_add_int},
        {"add_string",       MS_add_string},
        {"get",              MS_get},
        {"incr_outstanding", MS_incr_outstanding},
        {"decr_outstanding", MS_decr_outstanding},
        {"table",            MS_table},
        {"in_nets",          MS_in_nets},
        {"detect",           MS_detect},
        {"count",            MS_count},
        {"count_unique",     MS_count_unique},
        { NULL, NULL }
    };

    static const struct luaL_Reg fields[] = {
        {"addr1",      MSP_get_addr1},
        {"srcIp",      MSP_get_addr1},
        {"addr2",      MSP_get_addr2},
        {"dstIp",      MSP_get_addr2},
        {"port1",      MSP_get_port1},
        {"srcPort",    MSP_get_port1},
        {"port2",      MSP_get_port2},
        {"dstPort",    MSP_get_port2},
        {"protocol",   MSP_get_protocol},
        {"ipProtocol", MSP_get_protocol},
        { NULL, NULL }
    };
    const char *field = lua_tostring(L, 2);

    // session[nil] or any other key that isn't a string
    if (!field)
        return 0;

    for (int i = 0; fields[i].name; i++) {
        if (strcmp(fields[i].name, field) == 0) {
            return fields[i].func(L);
        }
    }

    for (int i = 0; methods[i].name; i++) {
        if (strcmp(methods[i].name, field) == 0) {
            lua_pushcfunction(L, methods[i].func);
            return 1;
        }
    }

    return 0;
}
/******************************************************************************/
void luaopen_arkimesession(lua_State *L)
{
    static const struct luaL_Reg methods[] = {
        {"__index", MSP__index},
        { NULL, NULL }
    };
    static const struct luaL_Reg functions[] = {
        { "http_on", MS_register_http_cb},
        { "register_save", MS_register_save_cb},
        { "register_pre_save", MS_register_pre_save_cb},
        { "register_body_feed", MS_register_body_feed},
        { "register_tcp_classifier", MS_register_tcp_classifier},
        { "register_udp_classifier", MS_register_udp_classifier},
        { "register_sctp_classifier", MS_register_sctp_classifier},
        { "register_sctp_protocol_classifier", MS_register_sctp_protocol_classifier},
        { "register_port_classifier", MS_register_port_classifier},
        { NULL, NULL }
    };
    static const struct luaL_Reg parserBufMethods[] = {
        {"__tostring", MPB_tostring},
        {"del", MPB_del},
        {"skip", MPB_skip},
        { NULL, NULL }
    };

    luaL_newmetatable(L, "ArkimeSession");
    lua_pushvalue(L, -1);
    lua_setfield(L, -2, "__index");
    luaL_setfuncs(L, methods, 0);
    luaL_newlib(L, functions);
    register_http_constants(L);
    register_port_constants(L);
    lua_setglobal(L, "ArkimeSession");

    luaL_newmetatable(L, "ArkimeParserBuf");
    lua_pushvalue(L, -1);
    lua_setfield(L, -2, "__index");
    luaL_setfuncs(L, parserBufMethods, 0);
    lua_pop(L, 1);

    if (certsField == 0)
        certsField = arkime_field_by_exp("cert");

    // molua_save frees the per session plugin data even if no script registers a save callback
    MS_register_all_save_cbs();
}
