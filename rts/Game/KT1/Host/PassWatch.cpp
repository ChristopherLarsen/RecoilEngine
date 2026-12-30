/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */

#include "PassWatch.h"

#include <set>

#include "Lua/LuaHandle.h"
#include "Lua/LuaUtils.h"
#include "System/Log/ILog.h"
#include "lib/lua/include/LuaInclude.h"

namespace KT1::PassWatch {
namespace {

constexpr int DEPTH = 4;        // DESIGN: tables in tables copied
constexpr int ROOM = 24;        // DESIGN: stack room

struct Watch {
	lua_State* L = nullptr;     // the synced LuaRules state; its end clears it (the guard's __gc)
	int fn = LUA_NOREF;
	std::set<std::string> keys; // pass, a newline, call-in
};
Watch& Live() {
	static Watch* w = new Watch();   // never freed: no destructor at exit
	return *w;
}
std::string Key(const std::string& pass, const char* callin) { return pass + "\n" + callin; }

int Gone(lua_State*) {
	Live() = {};
	return 0;
}

int LWatchPasses(lua_State* L) {
	if (!CLuaHandle::GetHandleSynced(L)) return 0;
	luaL_checktype(L, 1, LUA_TFUNCTION);
	Watch& w = Live();
	if (w.L != nullptr) luaL_unref(L, LUA_REGISTRYINDEX, w.fn);
	else {
		lua_newuserdata(L, 1);
		luaL_getmetatable(L, "kt1_pass_watch_mt");
		lua_setmetatable(L, -2);
		lua_setfield(L, LUA_REGISTRYINDEX, "kt1_pass_watch");
	}
	lua_pushvalue(L, 1);
	w.L = L;
	w.fn = luaL_ref(L, LUA_REGISTRYINDEX);
	return 0;
}

int LWatchPass(lua_State* L) {
	if (CLuaHandle::GetHandleSynced(L)) Live().keys.insert(Key(luaL_checkstring(L, 1), luaL_checkstring(L, 2)));
	return 0;
}

// the value at `i` of `from`, pushed on `to`
void Copy(lua_State* from, int i, lua_State* to, int depth) {
	if (i < 0) i = lua_gettop(from) + i + 1;
	switch (lua_type(from, i)) {
		case LUA_TNUMBER: lua_pushnumber(to, lua_tonumber(from, i)); return;
		case LUA_TBOOLEAN: lua_pushboolean(to, lua_toboolean(from, i)); return;
		case LUA_TSTRING: lua_pushstring(to, lua_tostring(from, i)); return;
		case LUA_TTABLE: break;
		default: lua_pushnil(to); return;
	}
	lua_newtable(to);
	if (depth == 0) return;
	lua_pushnil(from);
	while (lua_next(from, i) != 0) {
		Copy(from, -2, to, 0);
		Copy(from, -1, to, depth - 1);
		lua_rawset(to, -3);
		lua_pop(from, 1);
	}
}

} // namespace

bool Watched(const std::string& pass, const char* callin) {
	const Watch& w = Live();
	return w.L != nullptr && !w.keys.empty() && w.keys.count(Key(pass, callin)) != 0;
}

void Tell(bool before, const std::string& pass, const char* callin, lua_State* from, int first, int last, int answersFrom, int answersTo) {
	lua_State* L = Live().L;
	const int top = lua_gettop(L);
	luaL_checkstack(L, ROOM, "KT1 PassWatch");
	luaL_checkstack(from, ROOM, "KT1 PassWatch");
	lua_rawgeti(L, LUA_REGISTRYINDEX, Live().fn);
	lua_pushstring(L, before ? "before" : "after");
	lua_pushstring(L, pass.c_str());
	lua_pushstring(L, callin);
	lua_newtable(L);
	for (int i = answersFrom; i <= answersTo; ++i) {
		Copy(from, i, L, DEPTH);
		lua_rawseti(L, -2, i - answersFrom + 1);
	}
	for (int i = first; i <= last; ++i) Copy(from, i, L, DEPTH);
	if (lua_pcall(L, lua_gettop(L) - top - 1, 0, 0) != 0)
		LOG_L(L_ERROR, "[KT1] the watcher of pass %s, %s: %s", pass.c_str(), callin, lua_isstring(L, -1) ? lua_tostring(L, -1) : "error");
	lua_settop(L, top);
}

void PushLua(lua_State* L) {
	// made here, not when a watcher comes: a save names a C function only if the state held it as it started (SerializeLuaState)
	luaL_newmetatable(L, "kt1_pass_watch_mt");
	lua_pushcfunction(L, Gone);
	lua_setfield(L, -2, "__gc");
	lua_pop(L, 1);
	LuaPushRawNamedCFunc(L, "WatchPasses", LWatchPasses);
	LuaPushRawNamedCFunc(L, "WatchPass", LWatchPass);
}

} // namespace KT1::PassWatch
