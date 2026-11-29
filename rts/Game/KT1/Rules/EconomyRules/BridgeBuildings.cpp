/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 EconomyRules: Spring.KT1.EconomyRules (EconomyRulesBridge.h), the adjacency and build reason functions.

#include "EconomyRulesBridge.h"

#include <utility>
#include <vector>

#include "BridgeCommon.h"
#include "Game/KT1/Host/Check.h"
#include "Sim/Misc/TeamHandler.h"

namespace KT1::EconomyRules {

namespace {

constexpr int RESTRICTIONS_AT = 2;   // DESIGN: ReasonsPass's restrictions table
constexpr int CAPS_AT = 4;           // DESIGN: ReasonsPass's caps table

// ---- adjacency

int AdjacencyReset(lua_State* L) {
	System* system = Caller(L);
	if (system == nullptr) return 0;
	const Check::Running scope(NAME, system->Checking());
	system->ResetAdjacency();
	return 0;
}

int AdjacencyAdd(lua_State* L) {
	System* system = Caller(L);
	if (system == nullptr) return 0;
	const Check::Running scope(NAME, system->Checking());
	system->Add(luaL_checkint(L, 1), luaL_checkint(L, 2), luaL_checkfloat(L, 3));
	return 0;
}

int AdjacencyRemove(lua_State* L) {
	System* system = Caller(L);
	if (system == nullptr) return 0;
	const Check::Running scope(NAME, system->Checking());
	system->Remove(luaL_checkint(L, 1), luaL_checkfloat(L, 2));
	return 0;
}

// ---- build reasons

std::string TextField(lua_State* L, int at, const char* name) {
	lua_getfield(L, at, name);
	if (!lua_isstring(L, -1)) luaL_error(L, "Spring.KT1.EconomyRules.ReasonsReset: %s is not a text", name);
	std::string text = lua_tostring(L, -1);
	lua_pop(L, 1);
	return text;
}

int ReasonsReset(lua_State* L) {
	System* system = Caller(L);
	if (system == nullptr) return 0;
	const Check::Running scope(NAME, system->Checking());
	luaL_checktype(L, 1, LUA_TTABLE);
	CR::Reasons::Settings s;
	s.period = static_cast<int>(NumberField(L, 1, "period"));
	s.refresh = static_cast<int>(NumberField(L, 1, "refresh"));
	if (s.period <= 0 || s.refresh <= 0)
		luaL_error(L, "Spring.KT1.EconomyRules.ReasonsReset: period and refresh must be positive");
	s.textRestricted = TextField(L, 1, "restricted");
	s.textCap = TextField(L, 1, "cap");
	lua_getfield(L, 1, "tiers");
	if (lua_istable(L, -1)) {
		for (lua_pushnil(L); lua_next(L, -2) != 0; lua_pop(L, 1)) {
			if (lua_israwnumber(L, -2) && lua_isstring(L, -1))
				s.textTier[lua_tofloat(L, -2)] = lua_tostring(L, -1);   // DESIGN: the key under the value
		}
	}
	lua_pop(L, 1);
	system->ResetReasons(std::move(s), TrueField(L, 1, "debug"));
	return 0;
}

int ReasonsCreated(lua_State* L) {
	System* system = Caller(L);
	if (system == nullptr) return 0;
	const Check::Running scope(NAME, system->Checking());
	const int unit = luaL_checkint(L, 1);
	system->reasons.Created(unit, !system->buttons.Options(luaL_checkint(L, 2)).empty());
	return 0;
}

int ReasonsDestroyed(lua_State* L) {
	System* system = Caller(L);
	if (system == nullptr) return 0;
	const Check::Running scope(NAME, system->Checking());
	system->reasons.Destroyed(luaL_checkint(L, 1));
	return 0;
}

int ReasonsPass(lua_State* L) {
	System* system = Caller(L);
	if (system == nullptr) return 0;
	const Check::Running scope(NAME, system->Checking());
	const int frame = luaL_checkint(L, 1);
	luaL_checktype(L, RESTRICTIONS_AT, LUA_TTABLE);
	const std::string identity = luaL_checkstring(L, 3);   // DESIGN: the third argument
	if (lua_istable(L, CAPS_AT)) {
		std::vector<bool> caps(teamHandler.ActiveTeams());
		for (size_t team = 0; team < caps.size(); ++team) {
			lua_rawgeti(L, CAPS_AT, static_cast<int>(team));
			caps[team] = lua_toboolean(L, -1) != 0;
			lua_pop(L, 1);
		}
		system->reasons.Caps(caps);
	}
	system->buttons.lua = L;
	system->buttons.restrictedAt = RESTRICTIONS_AT;
	system->reasons.Pass(frame, identity, system->buttons);
	system->buttons.lua = nullptr;
	system->buttons.luaRead.clear();
	return 0;
}

int ReasonsLuaRead(lua_State* L) {
	System* system = Caller(L);
	if (system == nullptr || !system->Checking()) return 0;
	const int unit = luaL_checkint(L, 1);
	const int option = luaL_checkint(L, 2);
	system->buttons.luaRead[{unit, option}] = luaL_checkstring(L, 3);   // DESIGN: the third argument
	return 0;
}

} // namespace

void PushBuildingFunctions(lua_State* L) {
	LuaPushRawNamedCFunc(L, "AdjacencyReset", AdjacencyReset);
	LuaPushRawNamedCFunc(L, "AdjacencyAdd", AdjacencyAdd);
	LuaPushRawNamedCFunc(L, "AdjacencyRemove", AdjacencyRemove);
	LuaPushRawNamedCFunc(L, "ReasonsReset", ReasonsReset);
	LuaPushRawNamedCFunc(L, "ReasonsCreated", ReasonsCreated);
	LuaPushRawNamedCFunc(L, "ReasonsDestroyed", ReasonsDestroyed);
	LuaPushRawNamedCFunc(L, "ReasonsPass", ReasonsPass);
	LuaPushRawNamedCFunc(L, "ReasonsLuaRead", ReasonsLuaRead);
}

} // namespace KT1::EconomyRules
