/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 rule MatchStart: Spring.KT1.MatchStart, synced callers only (mch_start.lua, game_spawn.lua).
//   Set(revealed, protect steps, protect radius)   Layout(mode, auto team, seed, flex tolerance, { rating | false by slot }) -> { points }, { teams } | nil
//   Place(team, x, z): a test's   Position(team) -> x, y, z, point | nil   Prebuilt(team, { defs }) -> made   Allow(team, cmd, params) -> allowed
//   Positions(mode, { team, spot from 0, ... }, { x, y, z, ... })   Spawned(team) -> x, y, z | nil
//   Spawn(team, unit def, base, factory, generator, extractor defs, { x, z, ... }) -> unit | nil   Begin() -> first time

#include <string>
#include <vector>

#include "Game/KT1/Rules/Common/Doors.h"
#include "Game/KT1/Rules/MatchStart/MatchStartRule.h"
#include "Lua/LuaHandle.h"
#include "Lua/LuaUtils.h"
#include "Map/Ground.h"
#include "System/StringHash.h"
#include "System/TimeProfiler.h"

namespace KT1 {

namespace {

namespace MS = Core::MatchStart;
enum Arg { A1 = 1, A2, A3, A4, A5, A6, A7 };

MatchStart* Self(lua_State* L) {
	MatchStart* r = CLuaHandle::GetHandleSynced(L) ? MatchStart::Find() : nullptr;
	if (r == nullptr) luaL_error(L, "KT1.MatchStart is off or not asked by synced code");
	return r;
}
int Int(lua_State* L, int i) { return luaL_checkint(L, i); }
float Num(lua_State* L, int i) { return luaL_checkfloat(L, i); }
bool Bool(lua_State* L, int i) { return lua_toboolean(L, i) != 0; }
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
std::vector<int32_t> Ints(lua_State* L, int t) {
	std::vector<int32_t> out;
	for (const float v : Numbers(L, t)) out.push_back(static_cast<int32_t>(v));
	return out;
}
void PushList(lua_State* L, const std::vector<int32_t>& list) {
	lua_createtable(L, static_cast<int>(list.size()), 0);
	for (size_t i = 0; i < list.size(); ++i) {
		lua_pushnumber(L, list[i]);
		lua_rawseti(L, -2, static_cast<int>(i) + 1);
	}
}
int PushPlace(lua_State* L, const MS::Place& p) {
	lua_pushnumber(L, p.x);
	lua_pushnumber(L, p.y);
	lua_pushnumber(L, p.z);
	return 3;   // DESIGN: x, y, z
}

int LSet(lua_State* L) {
	MS::State& s = Self(L)->state;
	s.revealed = Bool(L, A1);
	s.protectSteps = Num(L, A2);
	s.protectRadius = Num(L, A3);
	return 0;
}
int LLayout(lua_State* L) {
	MatchStart* r = Self(L);
	MS::Spec spec;
	spec.mode = luaL_checkstring(L, A1);
	spec.autoTeam = luaL_optstring(L, A2, "none");
	spec.seed = Num(L, A3);
	spec.flexTolerance = Num(L, A4);
	const int n = lua_istable(L, A5) ? static_cast<int>(lua_objlen(L, A5)) : 0;
	for (int i = 1; i <= n; ++i) {
		lua_rawgeti(L, A5, i);
		spec.armies.push_back({lua_isnumber(L, -1) != 0, lua_isnumber(L, -1) ? lua_tofloat(L, -1) : 0.0f});
		lua_pop(L, 1);
	}
	const MS::Layout l = r->MakeLayout(spec);
	if (!r->state.hasLayout) return 0;
	PushList(L, l.pointOf);
	PushList(L, l.team);
	return 2;   // DESIGN: the lists pushed
}
int LPlace(lua_State* L) {
	const float x = Num(L, A2), z = Num(L, A3);
	Self(L)->state.positions[Int(L, A1)] = {x, CGround::GetHeightReal(x, z), z};
	return 0;
}
int LPosition(lua_State* L) {
	const MatchStart* r = Self(L);
	const auto it = r->state.positions.find(Int(L, A1));
	if (it == r->state.positions.end()) return 0;
	const int n = PushPlace(L, it->second);
	const auto p = r->state.pointOf.find(Int(L, A1));
	if (p == r->state.pointOf.end()) return n;
	lua_pushnumber(L, p->second);
	return n + 1;
}
int LPrebuilt(lua_State* L) { lua_pushnumber(L, Self(L)->Prebuilt(Int(L, A1), Ints(L, A2))); return 1; }
int LAllow(lua_State* L) { return Yes(L, Self(L)->Allow(Int(L, A1), Int(L, A2), Numbers(L, A3))); }
int LPositions(lua_State* L) {
	const std::vector<float> v = Numbers(L, A3);
	std::vector<MS::Place> spots;
	for (size_t i = 0; i + 2 < v.size(); i += 3) spots.push_back({v[i], v[i + 1], v[i + 2]});   // DESIGN: threes
	Self(L)->Positions(luaL_checkstring(L, A1), Ints(L, A2), spots);
	return 0;
}
int LSpawned(lua_State* L) {
	const MatchStart* r = Self(L);
	const auto it = r->state.spawned.find(Int(L, A1));
	return it != r->state.spawned.end() ? PushPlace(L, it->second) : 0;
}
int LSpawn(lua_State* L) {
	MatchStart* r = Self(L);
	ScopedTimer t(hashString("KT1::MatchStart"));
	const StartArmy army = {Int(L, A1), Int(L, A2), luaL_optint(L, A4, -1), luaL_optint(L, A5, -1), luaL_optint(L, A6, -1)};
	const std::vector<float> v = Numbers(L, A7);
	std::vector<MS::Point> points;
	for (size_t i = 0; i + 1 < v.size(); i += 2) points.push_back({v[i], v[i + 1]});   // DESIGN: pairs
	const int32_t u = r->Spawn(army, Bool(L, A3), points);
	if (u == Doors::NO_UNIT) return 0;
	lua_pushnumber(L, u);
	return 1;
}
int LBegin(lua_State* L) {
	MatchStart* r = Self(L);
	const bool first = !r->state.begun;
	r->state.begun = true;
	return Yes(L, first);
}

} // namespace

void MatchStart::PushLua(lua_State* L) {
	static constexpr luaL_Reg DOORS[] = {{"Set", LSet}, {"Layout", LLayout}, {"Place", LPlace}, {"Position", LPosition}, {"Prebuilt", LPrebuilt},
		{"Allow", LAllow}, {"Positions", LPositions}, {"Spawned", LSpawned}, {"Spawn", LSpawn}, {"Begin", LBegin}};
	for (const luaL_Reg& d : DOORS) LuaPushRawNamedCFunc(L, d.name, d.func);
}

} // namespace KT1
