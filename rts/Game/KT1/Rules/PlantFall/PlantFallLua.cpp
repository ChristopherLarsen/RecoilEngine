/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 rule PlantFall: Spring.KT1.PlantFall, synced callers only (map_plants.lua).
//   Values(sink low, high, no fire low, high: seconds; remove steps, spread, depth, tip, steps a second, singles, sink steps)
//   Def(def, kind 1 single | 2 cluster, depth, biome)   Singles(biome | nil: any, { defs })
//   Created(fid)  Destroyed(fid)  Hit(fid, def) -> a plant   Fall(fid, ux, uz)  Break(fid)  Frame(f, { unit, fid, ... } | nil)
//   Fall(fid, ux, uz, felling?)  Burning(fid) -> burning, fire end step  BurningCount()
//   CanIgnite(fid)  State(fid) -> at, sink at, gone at, no fire at, ux, uz | nil   Counts() -> fallen, broken   IsPlant(def)
//   LastFell() -> x, z of the last felling impact (R3b; 0, 0 before any), felling draws so far

#include <string>
#include <vector>

#include "Game/KT1/Rules/PlantFall/PlantFallRule.h"
#include "Lua/LuaHandle.h"
#include "Lua/LuaUtils.h"
#include "Sim/Misc/GlobalSynced.h"
#include "System/StringHash.h"
#include "System/TimeProfiler.h"

namespace KT1 {

namespace {

namespace PF = Core::PlantFall;
enum Arg { A1 = 1, A2, A3 };

PlantFall* Self(lua_State* L) {
	PlantFall* r = CLuaHandle::GetHandleSynced(L) ? PlantFall::Find() : nullptr;
	if (r == nullptr) luaL_error(L, "KT1.PlantFall is off or not asked by synced code");
	return r;
}
int Int(lua_State* L, int i) { return luaL_checkint(L, i); }
float Num(lua_State* L, int i) { return luaL_checkfloat(L, i); }
int Push(lua_State* L, float v) { lua_pushnumber(L, v); return 1; }
int Yes(lua_State* L, bool v) { lua_pushboolean(L, v); return 1; }
int LFall(lua_State* L) { Self(L)->Fall(Int(L, A1), Num(L, A2), Num(L, A3), gs->GetLuaSimFrame(), lua_toboolean(L, A3 + 1) != 0); return 0; }
int LBurning(lua_State* L) {   // (fid) -> burning, the step its fire ends (0: ended) | nil
	const PlantFall* r = Self(L);
	const auto it = r->state.burning.find(Int(L, A1));
	if (it == r->state.burning.end()) return Yes(L, false);
	Yes(L, true);
	Push(L, static_cast<float>(it->second));
	return 2;
}
int LBurningCount(lua_State* L) { return Push(L, static_cast<float>(Self(L)->state.burning.size())); }
int LBreak(lua_State* L) {
	const std::vector<int32_t> list = Self(L)->Break(Int(L, A1));
	lua_createtable(L, static_cast<int>(list.size()), 0);
	for (size_t i = 0; i < list.size(); ++i) {
		lua_pushnumber(L, list[i]);
		lua_rawseti(L, -2, static_cast<int>(i) + 1);
	}
	return 1;
}
int LCanIgnite(lua_State* L) { return Yes(L, Self(L)->CanIgnite(Int(L, A1))); }
int LState(lua_State* L) {
	const PlantFall* r = Self(L);
	const auto it = r->state.fallen.find(Int(L, A1));
	if (it == r->state.fallen.end()) return 0;
	const PF::Fallen& s = it->second;
	int n = 0;
	for (const int32_t v : {s.at, s.sinkAt, s.goneAt, s.noFireAt}) n += Push(L, static_cast<float>(v));
	n += Push(L, s.ux);
	return n + Push(L, s.uz);
}
int LCounts(lua_State* L) {
	const PlantFall* r = Self(L);
	Push(L, static_cast<float>(r->state.fell));
	Push(L, static_cast<float>(r->state.broken));
	return 2;
}
int LLastFell(lua_State* L) {
	const PlantFall* r = Self(L);
	Push(L, r->state.lastFellX);
	Push(L, r->state.lastFellZ);
	Push(L, static_cast<float>(r->state.fellDraws));
	return 3;
}
int LIsPlant(lua_State* L) { return Yes(L, Self(L)->state.DefOf(Int(L, A1)) != nullptr); }

} // namespace

void PlantFall::PushLua(lua_State* L) {
	static constexpr luaL_Reg DOORS[] = {{"Fall", LFall}, {"Break", LBreak}, {"CanIgnite", LCanIgnite}, {"State", LState}, {"Counts", LCounts}, {"IsPlant", LIsPlant},
		{"Burning", LBurning}, {"BurningCount", LBurningCount}, {"LastFell", LLastFell}};
	for (const luaL_Reg& d : DOORS) LuaPushRawNamedCFunc(L, d.name, d.func);
}

} // namespace KT1
