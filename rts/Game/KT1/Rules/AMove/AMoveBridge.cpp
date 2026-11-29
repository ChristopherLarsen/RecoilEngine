/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 AMove: Spring.KT1.AMove (AMoveBridge.h; LUA-FREE S03, S04). The pick and the builder step are native, so Pick and
// Stepping take an answer and do nothing with it; Events() lists what happened in this step's walk. Synced callers only.

#include "AMoveBridge.h"

#include "AMoveRuntime.h"
#include "AMoveTraceFeed.h"
#include "Lua/LuaHandle.h"
#include "Lua/LuaUtils.h"
#include "Sim/Misc/GlobalSynced.h"

namespace KT1 {

namespace {

namespace CA = Core::AMove;

constexpr int ARG_TAG = 2, ARG_X = 3, ARG_Y = 4, ARG_Z = 5;   // DESIGN: Start(unitID, tag, x, y, z)

AMove::Runtime* Synced(lua_State* L) { return CLuaHandle::GetHandleSynced(L) ? AMove::Live() : nullptr; }

void Number(lua_State* L, const char* key, float value) {
	lua_pushstring(L, key);
	lua_pushnumber(L, value);
	lua_rawset(L, -3);
}

void Text(lua_State* L, const char* key, const char* value) {
	lua_pushstring(L, key);
	lua_pushstring(L, value);
	lua_rawset(L, -3);
}

// the route's points as ord_orders.lua keeps them: pts = { { x, z }, ... }
void Points(lua_State* L, const CA::Route& route) {
	lua_pushstring(L, "pts");
	lua_createtable(L, static_cast<int>(route.points.size()), 0);
	for (size_t i = 0; i < route.points.size(); ++i) {
		lua_createtable(L, 2, 0);
		lua_pushnumber(L, route.points[i].x);
		lua_rawseti(L, -2, 1);
		lua_pushnumber(L, route.points[i].z);
		lua_rawseti(L, -2, 2);
		lua_rawseti(L, -2, static_cast<int>(i) + 1);
	}
	lua_rawset(L, -3);
}

const char* ModeName(CA::Mode mode) {
	switch (mode) {
		case CA::Mode::Route: return "route";
		case CA::Mode::Fight: return "fight";
		case CA::Mode::Halt: return "halt";
		case CA::Mode::Back: return "back";
	}
	return "";
}

int LEvents(lua_State* L) {
	const AMove::Runtime* r = Synced(L);
	if (r == nullptr) return 0;
	lua_createtable(L, static_cast<int>(r->state.events.size()), 0);
	for (size_t i = 0; i < r->state.events.size(); ++i) {
		lua_createtable(L, 0, 2);
		Number(L, "unit", static_cast<float>(r->state.events[i].unit));
		Text(L, "kind", CA::EventName(r->state.events[i].kind));
		lua_rawseti(L, -2, static_cast<int>(i) + 1);
	}
	return 1;
}

int LState(lua_State* L) {
	const AMove::Runtime* r = Synced(L);
	if (r == nullptr) return 0;
	const CA::State& s = r->state;
	const auto slot = s.SlotOf(luaL_checkint(L, 1));
	if (slot == Core::DenseIndex::NONE) return 0;
	lua_createtable(L, 0, 9);
	Number(L, "tag", static_cast<float>(s.tag[slot]));
	Text(L, "mode", ModeName(static_cast<CA::Mode>(s.mode[slot])));
	if (s.target[slot] != Core::Orders::NO_UNIT) Number(L, "target", static_cast<float>(s.target[slot]));
	Number(L, "gx", s.goal[slot].x);
	Number(L, "gy", s.goal[slot].y);
	Number(L, "gz", s.goal[slot].z);
	if (s.resume[slot].set) {
		Number(L, "rx", s.resume[slot].x);
		Number(L, "rz", s.resume[slot].z);
	}
	Points(L, s.route[slot]);
	return 1;
}

int LIgnored(lua_State*) { return 0; }

int LStart(lua_State* L) {
	AMove::Runtime* r = Synced(L);
	if (r == nullptr) return 0;
	CA::Walker w = AMove::WalkerOf(*r, gs->frameNum);
	CA::StartTask(w, luaL_checkint(L, 1), static_cast<uint32_t>(luaL_checkint(L, ARG_TAG)),
		{luaL_checkfloat(L, ARG_X), luaL_checkfloat(L, ARG_Y), luaL_checkfloat(L, ARG_Z)});
	return 0;
}

int LEnd(lua_State* L) {
	AMove::Runtime* r = Synced(L);
	if (r == nullptr) return 0;
	CA::Walker w = AMove::WalkerOf(*r, gs->frameNum);
	CA::EndTask(w, luaL_checkint(L, 1));
	return 0;
}

int LCapGroups(lua_State* L) {
	AMove::Runtime* r = Synced(L);
	if (r == nullptr) return 0;
	CA::Walker w = AMove::WalkerOf(*r, gs->frameNum);
	CA::CapGroups(w);
	return 0;
}

} // namespace

void PushAMoveBridge(lua_State* L) {
	LuaPushRawNamedCFunc(L, "Events", LEvents);
	LuaPushRawNamedCFunc(L, "State", LState);
	LuaPushRawNamedCFunc(L, "Pick", LIgnored);
	LuaPushRawNamedCFunc(L, "Stepping", LIgnored);
	LuaPushRawNamedCFunc(L, "Start", LStart);
	LuaPushRawNamedCFunc(L, "End", LEnd);
	LuaPushRawNamedCFunc(L, "CapGroups", LCapGroups);
	AMove::PushAMoveTrace(L);
}

} // namespace KT1
