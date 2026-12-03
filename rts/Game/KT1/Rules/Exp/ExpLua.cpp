/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 rule Exp: Spring.KT1.Exp, synced callers only (spc_exp.lua).
//   Defs(t)  t[defID] = { builder, flies, pod, spawn, delay, wander, damage, rate, range, lifetime, reclaim }
//   Allow(u, def, cmd, params, shift) -> allowed   AllowCreation(def, builder, { x, y, z, facing }) -> allowed
//   Created(u, def, builder)  Finished(u, def, team)  Destroyed(u, def, team, removed, reclaimed)  Frame(f)
//   Remnant(u) -> a remnant?   Building(carrier) -> n   Remnants() -> { { u, x, z, hits, last }, ... }   Notes() -> { { kind, ... }, ... } | nil

#include <vector>

#include "Game/KT1/Rules/Exp/ExpRule.h"
#include "Lua/LuaHandle.h"
#include "Lua/LuaUtils.h"
#include "Sim/Units/UnitDefHandler.h"
#include "System/StringHash.h"
#include "System/TimeProfiler.h"

namespace KT1 {

namespace EX = Core::Exp;

namespace {

enum Arg { A1 = 1, A2, A3, A4, A5 };

Exp* Self(lua_State* L) {
	Exp* r = CLuaHandle::GetHandleSynced(L) ? Exp::Find() : nullptr;
	if (r == nullptr) luaL_error(L, "KT1.Exp is off or not asked by synced code");
	return r;
}
int Int(lua_State* L, int i) { return luaL_checkint(L, i); }
std::optional<float> Get(lua_State* L, const char* key) {   // of the table on top
	lua_getfield(L, -1, key);
	std::optional<float> v;
	if (lua_isnumber(L, -1)) v = lua_tofloat(L, -1);
	lua_pop(L, 1);
	return v;
}
float Num(lua_State* L, const char* key) { return Get(L, key).value_or(0.0f); }
bool Flag(lua_State* L, const char* key) {
	lua_getfield(L, -1, key);
	const bool v = lua_toboolean(L, -1);
	lua_pop(L, 1);
	return v;
}
std::vector<float> Numbers(lua_State* L, int t) {
	std::vector<float> out;
	const int n = lua_istable(L, t) ? static_cast<int>(lua_objlen(L, t)) : 0;
	for (int i = 1; i <= n; ++i) {
		lua_rawgeti(L, t, i);
		out.push_back(lua_tofloat(L, -1));
		lua_pop(L, 1);
	}
	return out;
}

int LDefs(lua_State* L) {
	Exp* r = Self(L);
	luaL_checktype(L, A1, LUA_TTABLE);
	const int n = unitDefHandler->NumUnitDefs();
	r->state.defs.assign(static_cast<size_t>(n) + 1, {});
	for (int id = 1; id <= n; ++id) {
		lua_rawgeti(L, A1, id);
		if (lua_istable(L, -1)) {
			EX::Def& d = r->state.defs[static_cast<size_t>(id)];
			d.builder = Flag(L, "builder");
			d.flies = Flag(L, "flies");
			d.pod = static_cast<int32_t>(Num(L, "pod"));
			d.spawn = static_cast<int32_t>(Num(L, "spawn"));
			d.remnant = {Num(L, "delay"), Num(L, "wander"), Num(L, "damage"), Num(L, "rate"), Num(L, "range"), Get(L, "lifetime"), Flag(L, "reclaim")};
		}
		lua_pop(L, 1);
	}
	return 0;
}
int LAllow(lua_State* L) {
	lua_pushboolean(L, Self(L)->Allow(Int(L, A1), Int(L, A2), Int(L, A3), Numbers(L, A4), lua_toboolean(L, A5)));
	return 1;
}
int LAllowCreation(lua_State* L) {
	lua_pushboolean(L, Self(L)->AllowCreation(Int(L, A1), luaL_optint(L, A2, Doors::NO_UNIT), Numbers(L, A3)));
	return 1;
}
int LCreated(lua_State* L) { Self(L)->Created(Int(L, A1), Int(L, A2), luaL_optint(L, A3, Doors::NO_UNIT)); return 0; }
int LFinished(lua_State* L) { Self(L)->Finished(Int(L, A1), Int(L, A2), Int(L, A3)); return 0; }
int LDestroyed(lua_State* L) {
	Self(L)->Destroyed(Int(L, A1), Int(L, A2), Int(L, A3), lua_toboolean(L, A4), lua_toboolean(L, A5));
	return 0;
}
int LFrame(lua_State* L) {
	Exp* r = Self(L);
	ScopedTimer t(hashString("KT1::Exp"));
	r->Frame(Int(L, A1));
	return 0;
}
int LRemnant(lua_State* L) { lua_pushboolean(L, Self(L)->state.IsRemnant(Int(L, A1))); return 1; }
int LBuilding(lua_State* L) {
	const Exp* r = Self(L);
	const auto it = r->state.building.find(Int(L, A1));
	if (it == r->state.building.end()) return 0;
	lua_pushnumber(L, static_cast<float>(it->second));
	return 1;
}
int LRemnants(lua_State* L) {
	const Exp* r = Self(L);
	lua_createtable(L, static_cast<int>(r->state.live.size()), 0);
	int n = 0;
	for (const EX::Live& e : r->state.live) {
		const float row[] = {static_cast<float>(e.unit), e.x, e.z, static_cast<float>(e.hits), static_cast<float>(e.last)};
		lua_createtable(L, static_cast<int>(std::size(row)), 0);
		for (size_t k = 0; k < std::size(row); ++k) {
			lua_pushnumber(L, row[k]);
			lua_rawseti(L, -2, static_cast<int>(k) + 1);
		}
		lua_rawseti(L, -2, ++n);
	}
	return 1;
}
int LNotes(lua_State* L) { return Doors::PushNotes(L, Self(L)->notes); }

} // namespace

void Exp::PushLua(lua_State* L) {
	static constexpr luaL_Reg DOORS[] = {{"Defs", LDefs}, {"Allow", LAllow}, {"AllowCreation", LAllowCreation}, {"Created", LCreated},
		{"Finished", LFinished}, {"Destroyed", LDestroyed}, {"Frame", LFrame}, {"Remnant", LRemnant}, {"Building", LBuilding},
		{"Remnants", LRemnants}, {"Notes", LNotes}};
	for (const luaL_Reg& d : DOORS) LuaPushRawNamedCFunc(L, d.name, d.func);
}

} // namespace KT1
