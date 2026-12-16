/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 rule MatchStart: Spring.KT1.MatchStart, synced callers only (mch_start.lua, game_spawn.lua).
//   Set(revealed, protect steps, protect radius)   Layout(mode, auto team, seed, flex tolerance, { rating | false by slot }) -> { points }, { teams } | nil
//   Place(team, x, z): a test's   Position(team) -> x, y, z, point | nil   Prebuilt(team, { defs }) -> made   Spawned(team) -> x, y, z | nil
//   Fixture(on): a test's positions   Own(): the options' layout and values again

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

#include "Game/KT1/Rules/Common/Doors.h"
#include "Game/KT1/Rules/MatchStart/MatchStartRule.h"
#include "Lua/LuaHandle.h"
#include "Lua/LuaUtils.h"
#include "Map/Ground.h"
#include "Sim/Misc/GlobalConstants.h"
#include "Sim/Misc/GlobalSynced.h"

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
int LNoRushTicks(lua_State* L) {
	const auto* r = Self(L);
	const auto it = r->state.positions.find(Int(L, A1));
	if (it == r->state.positions.end()) return 0;
	const auto remaining = std::max(0.0f, r->state.protectSteps - static_cast<float>(gs->GetLuaSimFrame()));
	constexpr float HZ = 10.0f;   // PARITY:15-060 script timers are in tenths of a second
	lua_pushinteger(L, static_cast<int>(std::ceil(remaining * HZ / GAME_SPEED)));
	return 1;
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
int LSpawned(lua_State* L) {
	const MatchStart* r = Self(L);
	const auto it = r->state.spawned.find(Int(L, A1));
	return it != r->state.spawned.end() ? PushPlace(L, it->second) : 0;
}
int LFixture(lua_State* L) { Self(L)->state.fixture = Bool(L, A1); return 0; }   // a test's positions: the start makes no layout
int LOwn(lua_State* L) { Self(L)->OptionLayout(); return 0; }                    // the game's own layout and values again

} // namespace

void MatchStart::PushLua(lua_State* L) {
	static constexpr luaL_Reg DOORS[] = {{"Set", LSet}, {"Layout", LLayout}, {"Place", LPlace}, {"Position", LPosition}, {"Prebuilt", LPrebuilt},
		{"GetNoRushTicks", LNoRushTicks}, {"Spawned", LSpawned}, {"Fixture", LFixture}, {"Own", LOwn}};
	for (const luaL_Reg& d : DOORS) LuaPushRawNamedCFunc(L, d.name, d.func);
}

} // namespace KT1
