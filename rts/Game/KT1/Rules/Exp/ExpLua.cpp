/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 rule Exp: Spring.KT1.Exp, synced callers only (development and tests).
//   Remnant(u) -> a remnant?   Building(carrier) -> n   Remnants() -> { { u, x, z, hits, last }, ... }

#include <vector>

#include "Game/KT1/Rules/Exp/ExpRule.h"
#include "Lua/LuaHandle.h"
#include "Lua/LuaUtils.h"

namespace KT1 {

namespace EX = Core::Exp;

namespace {

enum Arg { A1 = 1 };

Exp* Self(lua_State* L) {
	Exp* r = CLuaHandle::GetHandleSynced(L) ? Exp::Find() : nullptr;
	if (r == nullptr) luaL_error(L, "KT1.Exp is off or not asked by synced code");
	return r;
}
int Int(lua_State* L, int i) { return luaL_checkint(L, i); }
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
} // namespace

void Exp::PushLua(lua_State* L) {
	static constexpr luaL_Reg DOORS[] = {{"Remnant", LRemnant}, {"Building", LBuilding}, {"Remnants", LRemnants}};
	for (const luaL_Reg& d : DOORS) LuaPushRawNamedCFunc(L, d.name, d.func);
}

} // namespace KT1
