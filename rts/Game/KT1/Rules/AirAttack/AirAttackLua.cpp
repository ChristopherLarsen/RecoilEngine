/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 rule AirAttack: Spring.KT1.AirAttack, synced callers only (mov_gunship_circle.lua, mov_air_pass.lua).
//   Values(lead, drift steps, near share, smallest extra, period, window, idle steps)
//   CircleDef(def, radius, height, drift, reacquire steps)   height, drift below 0: none      PassDef(def, swing, mult, trigger, hold)
//   CircleCreated(u)  CircleDestroyed(u)  CircleFrame(f)  PassCreated(u)  PassDestroyed(u)  PassOrdered(u)  PassFrame(f)
//   Circle(u) -> target, radius, side, goal x, goal z | nil   Tracked(u) -> bool   Hold(u) -> target, until | nil   Grounded(u) -> bool
//   Count(u) -> passes, break-offs, resumed | nil

#include "Game/KT1/Rules/AirAttack/AirAttackRule.h"
#include "Lua/LuaHandle.h"
#include "Lua/LuaUtils.h"
#include "Sim/Units/Unit.h"
#include "Sim/Units/UnitDef.h"
#include "System/StringHash.h"
#include "System/TimeProfiler.h"

namespace KT1 {

namespace {

namespace AA = Core::AirAttack;
enum Arg { A1 = 1, A2, A3, A4, A5, A6 };

AirAttack* Self(lua_State* L) {
	AirAttack* r = CLuaHandle::GetHandleSynced(L) ? AirAttack::Find() : nullptr;
	if (r == nullptr) luaL_error(L, "KT1.AirAttack is off or not asked by synced code");
	return r;
}
int Int(lua_State* L, int i) { return luaL_checkint(L, i); }
float Num(lua_State* L, int i) { return luaL_checkfloat(L, i); }
int Push(lua_State* L, float v) { lua_pushnumber(L, v); return 1; }
int Yes(lua_State* L, bool v) { lua_pushboolean(L, v); return 1; }

int LValues(lua_State* L) {
	AA::Values& v = Self(L)->state.values;
	v.lead = Num(L, A1);
	v.driftSteps = Num(L, A2);
	v.near = Num(L, A3);
	v.minExtra = Num(L, A4);
	v.period = Int(L, A5);
	v.window = Int(L, A6);
	v.idleEvery = Int(L, A6 + 1);
	return 0;
}
int LCircleDef(lua_State* L) { Self(L)->state.circleDefs[Int(L, A1)] = {Num(L, A2), Num(L, A3), Num(L, A4), Int(L, A5)}; return 0; }
int LPassDef(lua_State* L) { Self(L)->state.passDefs[Int(L, A1)] = {Num(L, A2), Num(L, A3), Num(L, A4), lua_toboolean(L, A5) != 0}; return 0; }
int LCircleCreated(lua_State* L) { Self(L)->CircleCreated(Int(L, A1)); return 0; }
int LCircleDestroyed(lua_State* L) { Self(L)->CircleDestroyed(Int(L, A1)); return 0; }
int LCircleFrame(lua_State* L) {
	AirAttack* r = Self(L);
	ScopedTimer t(hashString("KT1::AirAttack"));
	r->CircleFrame(Int(L, A1));
	return 0;
}
int LPassCreated(lua_State* L) { Self(L)->PassCreated(Int(L, A1)); return 0; }
int LPassDestroyed(lua_State* L) { Self(L)->state.passes.erase(Int(L, A1)); return 0; }
int LPassOrdered(lua_State* L) { Self(L)->PassOrdered(Int(L, A1)); return 0; }
int LPassFrame(lua_State* L) {
	AirAttack* r = Self(L);
	ScopedTimer t(hashString("KT1::AirAttack"));
	r->PassFrame(Int(L, A1));
	return 0;
}
int LCircle(lua_State* L) {
	const AirAttack* r = Self(L);
	const auto it = r->state.circles.find(Int(L, A1));
	const CUnit* u = Doors::Unit(Int(L, A1));
	if (it == r->state.circles.end() || it->second.target == AA::NONE || u == nullptr) return 0;
	const auto d = r->state.circleDefs.find(u->unitDef->id);
	Push(L, static_cast<float>(it->second.target));
	Push(L, d != r->state.circleDefs.end() ? d->second.radius : 0.0f);
	Push(L, it->second.dir);
	Push(L, it->second.gx);
	Push(L, it->second.gz);
	return 5;   // DESIGN: the values pushed
}
int LTracked(lua_State* L) { return Yes(L, Self(L)->state.circles.count(Int(L, A1)) != 0); }
int LHold(lua_State* L) {
	const AirAttack* r = Self(L);
	const auto it = r->state.circles.find(Int(L, A1));
	if (it == r->state.circles.end() || it->second.holdUntil == AA::NONE) return 0;
	return Push(L, static_cast<float>(it->second.holdTarget)) + Push(L, static_cast<float>(it->second.holdUntil));
}
int LGrounded(lua_State* L) {
	const CUnit* u = Doors::Unit(Int(L, A1));
	return Yes(L, u == nullptr || AirAttack::Grounded(*u));
}
int LCount(lua_State* L) {
	const AirAttack* r = Self(L);
	const auto it = r->state.passes.find(Int(L, A1));
	if (it == r->state.passes.end()) return 0;
	const int n = Push(L, static_cast<float>(it->second.passes)) + Push(L, static_cast<float>(it->second.wides));
	return n + Push(L, static_cast<float>(it->second.resumed));
}

} // namespace

void AirAttack::PushLua(lua_State* L) {
	static constexpr luaL_Reg DOORS[] = {{"Values", LValues}, {"CircleDef", LCircleDef}, {"PassDef", LPassDef}, {"CircleCreated", LCircleCreated},
		{"CircleDestroyed", LCircleDestroyed}, {"CircleFrame", LCircleFrame}, {"PassCreated", LPassCreated}, {"PassDestroyed", LPassDestroyed},
		{"PassOrdered", LPassOrdered}, {"PassFrame", LPassFrame}, {"Circle", LCircle}, {"Tracked", LTracked}, {"Hold", LHold}, {"Grounded", LGrounded},
		{"Count", LCount}};
	for (const luaL_Reg& d : DOORS) LuaPushRawNamedCFunc(L, d.name, d.func);
}

} // namespace KT1
