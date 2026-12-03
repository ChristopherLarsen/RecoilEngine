/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 rule Pickup: Spring.KT1.Pickup, synced callers only (ord_pickup.lua).
//   Values(creep share, strand steps, steps a second, creep steps)  Kinds({ def, reach, walk, def, ... })
//   Allow(u, team, cmd, params, shift, internal, ferry) -> allowed  Loading(t, c) -> runs  Loaded(c, t) -> of a load  Destroyed(u)  Frame(f)
//   Job(t) -> px, pz, gx, gz (nil: no goal yet), n | nil      Way(t, c) -> 0 | 1 walk | 2 stay | nil      Notes()

#include <string>
#include <vector>

#include "Game/KT1/Rules/Pickup/PickupRule.h"
#include "Lua/LuaHandle.h"
#include "Lua/LuaUtils.h"
#include "System/StringHash.h"
#include "System/TimeProfiler.h"

namespace KT1 {

namespace {

enum Arg { A1 = 1, A2, A3, A4, A5, A6 };

Pickup* Self(lua_State* L) {
	Pickup* r = CLuaHandle::GetHandleSynced(L) ? Pickup::Find() : nullptr;
	if (r == nullptr) luaL_error(L, "KT1.Pickup is off or not asked by synced code");
	return r;
}
int Int(lua_State* L, int i) { return luaL_checkint(L, i); }
int Yes(lua_State* L, bool v) { lua_pushboolean(L, v); return 1; }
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

int LValues(lua_State* L) {
	Core::Pickup::Values& v = Self(L)->state.values;
	v.creepShare = luaL_checkfloat(L, A1);
	v.strandSteps = luaL_checkfloat(L, A2);
	v.second = Int(L, A3);
	v.creepEvery = Int(L, A4);
	return 0;
}
int LKinds(lua_State* L) {
	Pickup* r = Self(L);
	const std::vector<float> v = Numbers(L, A1);
	r->state.kinds.clear();
	for (size_t i = 0; i + 2 < v.size(); i += 3) r->state.kinds[static_cast<int32_t>(v[i])] = {v[i + 1], v[i + 2]};   // DESIGN: threes
	return 0;
}
int LAllow(lua_State* L) {
	return Yes(L, Self(L)->Allow(Int(L, A1), Int(L, A2), Int(L, A3), Numbers(L, A4), lua_toboolean(L, A5), lua_toboolean(L, A6), lua_toboolean(L, A6 + 1)));
}
int LLoading(lua_State* L) { return Yes(L, Self(L)->Loading(Int(L, A1), Int(L, A2))); }
int LLoaded(lua_State* L) { return Yes(L, Self(L)->Loaded(Int(L, A1), Int(L, A2))); }
int LDestroyed(lua_State* L) { Self(L)->Destroyed(Int(L, A1)); return 0; }
int LFrame(lua_State* L) {
	Pickup* r = Self(L);
	ScopedTimer t(hashString("KT1::Pickup"));
	r->Frame(Int(L, A1));
	return 0;
}
int LJob(lua_State* L) {
	const Pickup* r = Self(L);
	const auto it = r->state.jobs.find(Int(L, A1));
	if (it == r->state.jobs.end()) return 0;
	const Core::Pickup::Job& j = it->second;
	lua_pushnumber(L, j.px);
	lua_pushnumber(L, j.pz);
	if (j.hasGoal) lua_pushnumber(L, j.gx); else lua_pushnil(L);
	if (j.hasGoal) lua_pushnumber(L, j.gz); else lua_pushnil(L);
	lua_pushnumber(L, static_cast<float>(j.seq.size()));
	return 5;   // DESIGN: the values pushed
}
int LWay(lua_State* L) {
	Pickup* r = Self(L);
	const auto it = r->state.jobs.find(Int(L, A1));
	const Core::Pickup::Member* m = it != r->state.jobs.end() ? it->second.Of(Int(L, A2)) : nullptr;
	if (m == nullptr) return 0;
	lua_pushnumber(L, static_cast<float>(m->way));
	return 1;
}
int LNotes(lua_State* L) { return Doors::PushNotes(L, Self(L)->notes); }

} // namespace

void Pickup::PushLua(lua_State* L) {
	static constexpr luaL_Reg DOORS[] = {{"Values", LValues}, {"Kinds", LKinds}, {"Allow", LAllow}, {"Loading", LLoading}, {"Loaded", LLoaded}, {"Destroyed", LDestroyed}, {"Frame", LFrame}, {"Job", LJob}, {"Way", LWay}, {"Notes", LNotes}};
	for (const luaL_Reg& d : DOORS) LuaPushRawNamedCFunc(L, d.name, d.func);
}

} // namespace KT1
