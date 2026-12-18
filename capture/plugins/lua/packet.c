/* packet.c  -- lua interface to packets before they are associated with sessions
 *
 * SPDX-License-Identifier: Apache-2.0
 */
#include "molua.h"

/******************************************************************************/
// What lua holds for the packet a callback is looking at. The packet is only
// valid while the callback runs, so packet is cleared when it returns.
typedef struct {
    ArkimePacketBatch_t *batch;
    ArkimePacket_t      *packet;
    const uint8_t       *data;
    int                  len;
    gboolean             taken;     // A run_*_cb returned DONT_PROCESS_OR_FREE, capture owns the packet now
} MP_t;

/******************************************************************************/
LOCAL MP_t *checkArkimePacket(lua_State *L, int index)
{
    MP_t *mp = (MP_t *)luaL_checkudata(L, index, "ArkimePacket");
    if (mp->taken)
        luaL_error(L, "ArkimePacket was taken by capture, a run_ethernet_cb or run_ip_cb returned DONT_PROCESS_OR_FREE");
    if (!mp->packet)
        luaL_error(L, "ArkimePacket is only valid inside the packet callback");
    return mp;
}
/******************************************************************************/
LOCAL ArkimePacketRC molua_packet_cb(ArkimePacketBatch_t *batch, ArkimePacket_t *const packet, const uint8_t *data, int len, void *cbuw)
{
    // Chunks from the s3/http schemes are processed on the main thread, and so are the packets
    // arkime_packet_frags_flush gives up on when a live capture exits. It has no reader
    // interpreter, so packet callbacks can't run for them. Say so instead of silently skipping.
    if (molua_readerThread < 0) {
        LOG_RATE(60, "WARNING - lua packet callbacks are not run for packets processed on the main thread (s3/http schemes, unfinished tunnel fragments at exit)");
        return ARKIME_PACKET_DO_PROCESS;
    }

    // The reader interpreter is closed by the reader exit hook, which for main loop
    // based readers can run while a dispatch is still pending
    lua_State *L = readerLs[molua_readerThread];
    if (!L)
        return ARKIME_PACKET_DO_PROCESS;

    // A callback can run inside another, from run_ethernet_cb or run_ip_cb on a nested encapsulation
    if (!lua_checkstack(L, 5)) {
        LOG_RATE(60, "ERROR - lua packet callback %s nested too deep, skipping", (char *)cbuw);
        return ARKIME_PACKET_DO_PROCESS;
    }

    MP_t *mp = (MP_t *)lua_newuserdata(L, sizeof(MP_t));
    mp->batch = batch;
    mp->packet = packet;
    mp->data = data;
    mp->len = len;
    mp->taken = FALSE;
    luaL_getmetatable(L, "ArkimePacket");
    lua_setmetatable(L, -2);

    lua_getglobal(L, cbuw);
    lua_pushvalue(L, -2);
    lua_pushlstring(L, (char *)data, len);

    // Packet data can make a script fail, so don't exit capture
    lua_Integer rc = ARKIME_PACKET_DO_PROCESS;
    if (lua_pcall(L, 2, 1, 0) != 0) {
        LOG_RATE(60, "ERROR - lua packet callback %s failed, skipping: %s", (char *)cbuw, lua_tostring(L, -1));
    } else if (lua_isnumber(L, -1)) {
        // Anything that isn't a return code means process the packet
        rc = lua_tointeger(L, -1);
        if (rc < 0 || rc >= ARKIME_PACKET_MAX)
            rc = ARKIME_PACKET_DO_PROCESS;
    }

    if (mp->taken) {
        // A nested run gave the packet to capture, like a fragment, whatever the script returned
        rc = ARKIME_PACKET_DONT_PROCESS_OR_FREE;
    } else if (rc == ARKIME_PACKET_DONT_PROCESS_OR_FREE) {
        // Nothing took the packet, so it still has to be freed
        LOG_RATE(60, "ERROR - lua packet callback %s returned DONT_PROCESS_OR_FREE for a packet no run_ethernet_cb or run_ip_cb took, using DONT_PROCESS", (char *)cbuw);
        rc = ARKIME_PACKET_DONT_PROCESS;
    } else if (rc == ARKIME_PACKET_DO_PROCESS && !arkime_packet_offsets_valid(packet)) {
        // What the callback set is about to be used to read the packet
        LOG_RATE(60, "ERROR - lua packet callback %s left the packet's offsets outside of its %u bytes, marking corrupt", (char *)cbuw, packet->pktlen);
        rc = ARKIME_PACKET_CORRUPT;
    }

    mp->packet = NULL;
    lua_pop(L, 2);

    return rc;
}
/******************************************************************************/
LOCAL int MP_set_cb(lua_State *L, gboolean ethernet)
{
    if (lua_gettop(L) != 2 || !lua_isinteger(L, 1) || !lua_isstring(L, 2)) {
        return luaL_error(L, "usage: <type> <function name>");
    }

    if (!molua_loading) {
        return luaL_error(L, "packet callbacks can only be registered at start up");
    }

    lua_Integer type = lua_tointeger(L, 1);
    if (type < 0 || type > (ethernet ? 0xffff : 0xff)) {
        return luaL_error(L, "invalid type");
    }

    // Every interpreter runs the script and checks the arguments, only the first one
    // registers. The reader interpreters find the function by name when the callback runs.
    if (!molua_is_first(L))
        return 0;

    molua_packetCbs = 1;
    char *function = g_strdup(lua_tostring(L, 2));
    if (ethernet)
        arkime_packet_set_ethernet_cb2(type, molua_packet_cb, function);
    else
        arkime_packet_set_ip_cb2(type, molua_packet_cb, function);

    return 0;
}
/******************************************************************************/
LOCAL int MP_set_ethernet_cb(lua_State *L)
{
    return MP_set_cb(L, TRUE);
}
/******************************************************************************/
LOCAL int MP_set_ip_cb(lua_State *L)
{
    return MP_set_cb(L, FALSE);
}
/******************************************************************************/
LOCAL int MP_run_cb(lua_State *L, gboolean ethernet)
{
    if (lua_gettop(L) != 4 || !lua_isuserdata(L, 1) || !lua_isinteger(L, 2) || !lua_isinteger(L, 3) || !lua_isstring(L, 4)) {
        return luaL_error(L, "usage: <packet> <offset> <type> <description>");
    }

    MP_t *mp = checkArkimePacket(L, 1);
    lua_Integer offset = lua_tointeger(L, 2);
    if (offset < 0 || offset > mp->len) {
        return luaL_error(L, "offset is outside of the packet data");
    }

    ArkimePacketRC rc;
    if (ethernet)
        rc = arkime_packet_run_ethernet_cb(mp->batch, mp->packet, mp->data + offset, mp->len - offset, lua_tointeger(L, 3), lua_tostring(L, 4));
    else
        rc = arkime_packet_run_ip_cb(mp->batch, mp->packet, mp->data + offset, mp->len - offset, lua_tointeger(L, 3), lua_tostring(L, 4));

    // Capture has the packet now, it may already be freed or on another thread
    if (rc == ARKIME_PACKET_DONT_PROCESS_OR_FREE)
        mp->taken = TRUE;

    lua_pushinteger(L, rc);
    return 1;
}
/******************************************************************************/
LOCAL int MP_run_ethernet_cb(lua_State *L)
{
    return MP_run_cb(L, TRUE);
}
/******************************************************************************/
LOCAL int MP_run_ip_cb(lua_State *L)
{
    return MP_run_cb(L, FALSE);
}
/******************************************************************************/
#define MP_GET(name) \
    if (strcmp(field, #name) == 0) { \
        lua_pushinteger(L, packet->name); \
        return 1; \
    }

LOCAL int MP_get(lua_State *L)
{
    if (lua_gettop(L) != 2 || !lua_isuserdata(L, 1) || !lua_isstring(L, 2)) {
        return luaL_error(L, "usage: <packet> <field>");
    }

    const ArkimePacket_t *packet = checkArkimePacket(L, 1)->packet;
    const char           *field = lua_tostring(L, 2);

    MP_GET(copied);
    MP_GET(direction);
    MP_GET(etherOffset);
    MP_GET(ipOffset);
    MP_GET(ipProtocol);
    MP_GET(mProtocol);
    MP_GET(outerEtherOffset);
    MP_GET(outerIpOffset);
    MP_GET(outerv6);
    MP_GET(payloadLen);
    MP_GET(payloadOffset);
    MP_GET(pktlen);
    MP_GET(readerPos);
    MP_GET(tunnel);
    MP_GET(v6);
    MP_GET(vlan);
    MP_GET(vni);
    MP_GET(wasfrag);
    MP_GET(writerFileNum);
    MP_GET(writerFilePos);

    if (strcmp(field, "readerFilePos") == 0) {
        // A reassembled packet wasn't read from the file, the space holds its fragPackets
        lua_pushinteger(L, packet->wasfrag ? 0 : packet->readerFilePos);
        return 1;
    }

    // The same as python, a field that doesn't exist is logged and has no value
    LOG_RATE(60, "Unknown field '%s' in packet:get()", field);
    lua_pushnil(L);
    return 1;
}
/******************************************************************************/
#define MP_SET(name) \
    if (strcmp(field, #name) == 0) { \
        packet->name = value; \
        return 0; \
    }

LOCAL int MP_set(lua_State *L)
{
    if (lua_gettop(L) != 3 || !lua_isuserdata(L, 1) || !lua_isstring(L, 2) || !lua_isinteger(L, 3)) {
        return luaL_error(L, "usage: <packet> <field> <integer>");
    }

    ArkimePacket_t *packet = checkArkimePacket(L, 1)->packet;
    const char     *field = lua_tostring(L, 2);
    // Signed, so a negative offset is refused instead of wrapping to a huge one that passes the checks
    const lua_Integer value = lua_tointeger(L, 3);

    // What is set gets used to read the packet, and the offsets are 11 bit fields. mProtocol is read only, a script can't
    // register a protocol and the functions of an existing one crash on a packet that wasn't decoded for it.
    if (((strcmp(field, "etherOffset") == 0 || strcmp(field, "outerEtherOffset") == 0) && (value < 0 || value > 0x7ff || value + 14 > packet->pktlen)) ||
        (strcmp(field, "outerIpOffset") == 0 && (value < 0 || value > 0x7ff || value + 20 > packet->pktlen)) ||
        ((strcmp(field, "payloadLen") == 0 || strcmp(field, "payloadOffset") == 0) && (value < 0 || value > packet->pktlen))) {
        return luaL_error(L, "%s is outside of the %d byte packet", field, (int)packet->pktlen);
    }

    MP_SET(etherOffset);
    MP_SET(outerEtherOffset);
    MP_SET(outerIpOffset);
    MP_SET(outerv6);
    MP_SET(payloadLen);
    MP_SET(payloadOffset);
    MP_SET(tunnel);
    MP_SET(v6);
    MP_SET(vlan);
    MP_SET(vni);

    LOG_RATE(60, "Unknown or read only field '%s' in packet:set()", field);
    return 0;
}
/******************************************************************************/
LOCAL int MP_tostring(lua_State *L)
{
    const MP_t *mp = (MP_t *)luaL_checkudata(L, 1, "ArkimePacket");
    lua_pushfstring(L, "ArkimePacket: %p", mp->packet);
    return 1;
}
/******************************************************************************/
void luaopen_arkimepacket(lua_State *L)
{
    static const struct luaL_Reg methods[] = {
        {"__tostring",      MP_tostring},
        {"get",             MP_get},
        {"set",             MP_set},
        {"run_ethernet_cb", MP_run_ethernet_cb},
        {"run_ip_cb",       MP_run_ip_cb},
        { NULL, NULL }
    };
    static const struct luaL_Reg functions[] = {
        {"set_ethernet_cb", MP_set_ethernet_cb},
        {"set_ip_cb",       MP_set_ip_cb},
        { NULL, NULL }
    };
    static const struct {
        const char *name;
        int         value;
    } constants[] = {
        { "DO_PROCESS",           ARKIME_PACKET_DO_PROCESS },
        { "CORRUPT",              ARKIME_PACKET_CORRUPT },
        { "UNKNOWN_ETHER",        ARKIME_PACKET_UNKNOWN_ETHER },
        { "UNKNOWN_IP",           ARKIME_PACKET_UNKNOWN_IP },
        { "DONT_PROCESS",         ARKIME_PACKET_DONT_PROCESS },
        { "DONT_PROCESS_OR_FREE", ARKIME_PACKET_DONT_PROCESS_OR_FREE }
    };

    luaL_newmetatable(L, "ArkimePacket");
    lua_pushvalue(L, -1);
    lua_setfield(L, -2, "__index");
    luaL_setfuncs(L, methods, 0);

    luaL_newlib(L, functions);
    for (size_t i = 0; i < ARRAY_LEN(constants); i++) {
        lua_pushinteger(L, constants[i].value);
        lua_setfield(L, -2, constants[i].name);
    }
    lua_setglobal(L, "ArkimePacket");
}
