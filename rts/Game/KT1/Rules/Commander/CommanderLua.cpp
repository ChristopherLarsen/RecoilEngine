/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 rule Commander: Spring.KT1.Commander, synced callers only (unit_cmd_core, unit_cmd_shot, unit_cmd_move, unit_cmd_death).
//   Values({ numbers: the order of Core/Commander/CommanderState.h Values })  Def(def, command, mobile, structure, death scale, regen)
//   Created(u)  Destroyed(u)  Allow(u, cmd, player) -> allowed  BaseStores(team)  Frame(f, income a settle, extra mass, extra energy)
//   MoveAllow(u, cmd, params, shift) -> allowed  MoveFrame(f)  ShotAllow(u, team) -> allowed  Auto(u, on)  ShotCreated(pro, owner)  ShotGone(pro)
//   Impact(pro, x, y, z, attacker | nil)  ShotFrame(f)  Forget(u)  Died(u)  Gone(u)  Unit(u) -> born, team, arriving, at start, dead | nil  Notes()

#include <string>
#include <vector>

#include "Game/KT1/Core/FxEvents/FxEvent.h"
#include "Game/KT1/Host/DisplayEvents.h"
#include "Game/KT1/Rules/Commander/CommanderRule.h"
#include "Lua/LuaHandle.h"
#include "Lua/LuaUtils.h"
#include "Sim/Misc/GlobalSynced.h"
#include "System/StringHash.h"
#include "System/TimeProfiler.h"

namespace KT1 {

namespace {

namespace CO = Core::Commander;
enum Arg { A1 = 1, A2, A3, A4, A5, A6 };

Commander* Self(lua_State* L) {
	Commander* r = CLuaHandle::GetHandleSynced(L) ? Commander::Find() : nullptr;
	if (r == nullptr) luaL_error(L, "KT1.Commander is off or not asked by synced code");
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
struct Take {                       // the values in their structs' order
	const std::vector<float>& from;
	size_t at = 0;
	void One(float& v) { v = at < from.size() ? from[at] : 0.0f; ++at; }
	template<class T> void One(T& v) { v.Walk(*this); }
	template<class... T> void operator()(T&... v) { (One(v), ...); }
};

int LValues(lua_State* L) {
	Commander* r = Self(L);
	const std::vector<float> list = Numbers(L, A1);
	Take take{list};
	r->state.values.Walk(take);
	if (take.at != list.size()) luaL_error(L, "KT1.Commander.Values: %d numbers, not %d", static_cast<int>(list.size()), static_cast<int>(take.at));
	return 0;
}
int LDef(lua_State* L) {
	CO::Def& d = Self(L)->state.defs[Int(L, A1)];
	d.command = Bool(L, A2);
	d.mobile = Bool(L, A3);
	d.structure = Bool(L, A4);
	d.deathScale = Num(L, A5);
	d.regen = Num(L, A6);
	return 0;
}
int LCreated(lua_State* L) { Self(L)->Created(Int(L, A1)); return 0; }
int LDestroyed(lua_State* L) { Self(L)->Destroyed(Int(L, A1)); return 0; }
int LAllow(lua_State* L) { return Yes(L, Self(L)->Allow(Int(L, A1), Int(L, A2), Bool(L, A3))); }
int LBaseStores(lua_State* L) { Self(L)->BaseStores(Int(L, A1)); return 0; }
int LFrame(lua_State* L) {
	Commander* r = Self(L);
	ScopedTimer t(hashString("KT1::Commander"));
	r->Frame(Int(L, A1), Num(L, A2), Num(L, A3), Num(L, A4));
	return 0;
}
int LMoveAllow(lua_State* L) { return Yes(L, Self(L)->MoveAllow(Int(L, A1), Int(L, A2), Numbers(L, A3), Bool(L, A4))); }
int LMoveFrame(lua_State* L) { Self(L)->MoveFrame(Int(L, A1)); return 0; }
int LShotAllow(lua_State* L) { return Yes(L, Self(L)->ShotAllow(Int(L, A1), Int(L, A2))); }
int LAuto(lua_State* L) {
	Commander* r = Self(L);
	if (Bool(L, A2)) r->state.automatic[Int(L, A1)] = 1;
	else r->state.automatic.erase(Int(L, A1));
	return 0;
}
int LShotCreated(lua_State* L) { Self(L)->ShotCreated(Int(L, A1), Int(L, A2)); return 0; }
int LShotGone(lua_State* L) { Self(L)->ShotGone(Int(L, A1)); return 0; }
int LImpact(lua_State* L) {
	const float p[3] = {Num(L, A2), Num(L, A3), Num(L, A4)};
	Self(L)->Impact(Int(L, A1), p, lua_isnumber(L, A5) ? lua_toint(L, A5) : Doors::NO_UNIT);
	return 0;
}
int LShotFrame(lua_State* L) { Self(L)->ShotFrame(Int(L, A1)); return 0; }
int LForget(lua_State* L) {
	Commander* r = Self(L);
	r->ShotForget(Int(L, A1));
	return 0;
}
int LMoveForget(lua_State* L) { Self(L)->state.direct.erase(Int(L, A1)); return 0; }
// a command unit removed without dying: the look's mark alone
int LGone(lua_State* L) {
	Core::Fx::CommanderBlast m;
	m.unit = Int(L, A1);
	m.killStep = gs->GetLuaSimFrame();
	m.noBlast = 1;
	DisplayEvents::Send(m);
	return 0;
}
int LDied(lua_State* L) { Self(L)->Died(Int(L, A1)); return 0; }
int LUnit(lua_State* L) {
	const Commander* r = Self(L);
	const auto it = r->state.units.find(Int(L, A1));
	if (it == r->state.units.end()) return 0;
	const CO::Unit& c = it->second;
	lua_pushnumber(L, static_cast<float>(c.born));
	lua_pushnumber(L, static_cast<float>(c.team));
	lua_pushboolean(L, c.arriving);
	lua_pushboolean(L, c.atStart);
	lua_pushboolean(L, c.dead);
	return 5;   // DESIGN: the values pushed
}
int LNotes(lua_State* L) { return Doors::PushNotes(L, Self(L)->notes); }

} // namespace

void Commander::PushLua(lua_State* L) {
	static constexpr luaL_Reg DOORS[] = {{"Values", LValues}, {"Def", LDef}, {"Created", LCreated}, {"Destroyed", LDestroyed}, {"Allow", LAllow},
		{"BaseStores", LBaseStores}, {"Frame", LFrame}, {"MoveAllow", LMoveAllow}, {"MoveFrame", LMoveFrame}, {"MoveForget", LMoveForget},
		{"ShotAllow", LShotAllow}, {"Auto", LAuto}, {"ShotCreated", LShotCreated}, {"ShotGone", LShotGone}, {"Impact", LImpact},
		{"ShotFrame", LShotFrame}, {"Forget", LForget}, {"Died", LDied}, {"Gone", LGone}, {"Unit", LUnit}, {"Notes", LNotes}};
	for (const luaL_Reg& d : DOORS) LuaPushRawNamedCFunc(L, d.name, d.func);
}

} // namespace KT1
