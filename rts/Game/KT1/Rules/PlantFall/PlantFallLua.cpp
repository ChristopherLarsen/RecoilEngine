/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 rule PlantFall: Spring.KT1.PlantFall, synced callers only (map_plants.lua).
//   Values(sink low, high, no fire low, high: seconds; remove steps, spread, depth, tip, steps a second, singles, sink steps)
//   Def(def, kind 1 single | 2 cluster, depth, biome)   Singles(biome | nil: any, { defs })
//   Created(fid)  Destroyed(fid)  Hit(fid, def) -> a plant   Fall(fid, ux, uz)  Break(fid)  Frame(f, { unit, fid, ... } | nil)
//   CanIgnite(fid)  State(fid) -> at, sink at, gone at, no fire at, ux, uz | nil   Counts() -> fallen, broken   IsPlant(def)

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
enum Arg { A1 = 1, A2, A3, A4, A5, A6, A7, A8, A9, A10, A11 };

PlantFall* Self(lua_State* L) {
	PlantFall* r = CLuaHandle::GetHandleSynced(L) ? PlantFall::Find() : nullptr;
	if (r == nullptr) luaL_error(L, "KT1.PlantFall is off or not asked by synced code");
	return r;
}
int Int(lua_State* L, int i) { return luaL_checkint(L, i); }
float Num(lua_State* L, int i) { return luaL_checkfloat(L, i); }
int Push(lua_State* L, float v) { lua_pushnumber(L, v); return 1; }
int Yes(lua_State* L, bool v) { lua_pushboolean(L, v); return 1; }
std::vector<int32_t> Ints(lua_State* L, int t) {
	std::vector<int32_t> out;
	const int n = lua_istable(L, t) ? static_cast<int>(lua_objlen(L, t)) : 0;
	for (int i = 1; i <= n; ++i) {
		lua_rawgeti(L, t, i);
		out.push_back(lua_toint(L, -1));
		lua_pop(L, 1);
	}
	return out;
}

int LValues(lua_State* L) {
	Self(L)->state.values = {Num(L, A1), Num(L, A2), Num(L, A3), Num(L, A4), Num(L, A5), Num(L, A6), Num(L, A7), Num(L, A8), Num(L, A9), Int(L, A10), Int(L, A11)};
	return 0;
}
int LDef(lua_State* L) { Self(L)->state.defs[Int(L, A1)] = {Int(L, A2), Num(L, A3), luaL_checkstring(L, A4)}; return 0; }
int LSingles(lua_State* L) {
	PlantFall* r = Self(L);
	if (lua_isstring(L, A1)) r->state.singlesOf.push_back({lua_tostring(L, A1), Ints(L, A2)});
	else r->state.anySingles = Ints(L, A2);
	return 0;
}
int LCreated(lua_State* L) { Self(L)->Created(Int(L, A1)); return 0; }
int LDestroyed(lua_State* L) { Self(L)->state.fallen.erase(Int(L, A1)); return 0; }
int LHit(lua_State* L) { return Yes(L, Self(L)->Hit(Int(L, A1), Int(L, A2))); }
int LFall(lua_State* L) { Self(L)->Fall(Int(L, A1), Num(L, A2), Num(L, A3), gs->frameNum); return 0; }
int LBreak(lua_State* L) {
	const std::vector<int32_t> list = Self(L)->Break(Int(L, A1));
	lua_createtable(L, static_cast<int>(list.size()), 0);
	for (size_t i = 0; i < list.size(); ++i) {
		lua_pushnumber(L, list[i]);
		lua_rawseti(L, -2, static_cast<int>(i) + 1);
	}
	return 1;
}
int LFrame(lua_State* L) {
	PlantFall* r = Self(L);
	ScopedTimer t(hashString("KT1::PlantFall"));
	r->Frame(Int(L, A1), Ints(L, A2));
	return 0;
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
	return Push(L, static_cast<float>(r->state.fell)) + Push(L, static_cast<float>(r->state.broken));
}
int LIsPlant(lua_State* L) { return Yes(L, Self(L)->state.DefOf(Int(L, A1)) != nullptr); }

} // namespace

void PlantFall::PushLua(lua_State* L) {
	static constexpr luaL_Reg DOORS[] = {{"Values", LValues}, {"Def", LDef}, {"Singles", LSingles}, {"Created", LCreated}, {"Destroyed", LDestroyed},
		{"Hit", LHit}, {"Fall", LFall}, {"Break", LBreak}, {"Frame", LFrame}, {"CanIgnite", LCanIgnite}, {"State", LState}, {"Counts", LCounts},
		{"IsPlant", LIsPlant}};
	for (const luaL_Reg& d : DOORS) LuaPushRawNamedCFunc(L, d.name, d.func);
}

} // namespace KT1
