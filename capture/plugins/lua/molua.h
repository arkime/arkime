/* SPDX-License-Identifier: Apache-2.0 */
#ifndef _ARKIME_LUA_
#define _ARKIME_LUA_
#include "arkime.h"
#include "lua.h"
#include "lauxlib.h"
#include "lualib.h"

extern ArkimeConfig_t        config;

void luaopen_arkimehttpservice(lua_State *L);
void luaopen_arkimesession(lua_State *L);
void luaopen_arkimedata(lua_State *L);
void luaopen_arkimepacket(lua_State *L);

void molua_stackDump (lua_State *L);

typedef struct {
    const char   *str;
    int           len;
    uint8_t       needFree;
    uint8_t       invalid;              // True if the pointer is no longer valid
} MD_t;

#define MOLUA_REF_MAX_CNT 32

#define MOLUA_REF_HTTP 0
#define MOLUA_REF_SMTP 1
#define MOLUA_REF_HTTP_CB_FIRST 2
#define MOLUA_REF_HTTP_MESSAGE_BEGIN 2
#define MOLUA_REF_HTTP_URL 3
#define MOLUA_REF_HTTP_HEADER_FIELD 4
#define MOLUA_REF_HTTP_HEADER_VALUE 5
#define MOLUA_REF_HTTP_HEADERS_COMPLETE 6
#define MOLUA_REF_HTTP_BODY 7
#define MOLUA_REF_HTTP_MESSAGE_COMPLETE 8
#define MOLUA_REF_HTTP_HEADER_FIELD_RAW 9
#define MOLUA_REF_HTTP_CB_LAST 9
#define MOLUA_REF_PRE_SAVE 10
#define MOLUA_REF_SAVE 11
#define MOLUA_REF_SIZE 12

typedef struct {
    uint32_t callbackOff[MOLUA_REF_SIZE];
    long     table;
    int      sessionRef;                // The one ArkimeSession userdata of the session, made invalid when it is freed
    char     done_message_begin[2];     // 0 for REQ, 1 for RESP
} MoluaPlugin_t;

MD_t *molua_pushArkimeData (lua_State *L, const char *str, int len);
void molua_pushArkimeSession(lua_State *L, ArkimeSession_t *session);
void MD_markInvalid(lua_State *L, int index);

extern int molua_pluginIndex;

// One interpreter per packet thread
extern lua_State *Ls[ARKIME_MAX_PACKET_THREADS];

// One interpreter per reader thread, only created when a script registers packet callbacks
extern lua_State *readerLs[MAX_INTERFACES * MAX_THREADS_PER_INTERFACE];
extern __thread int molua_readerThread;  // Reader thread index of the current thread, or -1
extern __thread int molua_loading;       // True while this thread is running a script's top level
extern int molua_packetCbs;              // True if a script registered packet callbacks

int molua_packet_thread(lua_State *L);
gboolean molua_is_first(lua_State *L);

#endif
