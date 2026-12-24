/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 rule AirAttack: Spring.KT1.AirAttack, synced callers only (mov_gunship_circle.lua, mov_air_pass.lua).
//   Values(lead, near share, smallest extra, radius band, air share, height share, period, window, idle steps)
//   CircleDef(def, range, height, re-roll steps, reacquire steps, start turn, may flip direction)   height below 0: none      PassDef(def, swing, mult, trigger, hold)
//   CircleCreated(u)  CircleDestroyed(u)  CircleFrame(f)  PassCreated(u)  PassDestroyed(u)  PassOrdered(u)  PassFrame(f)
//   Circle(u) -> target, radius, side, goal x, goal z | nil (not circling, or not yet)   Tracked(u) -> bool   Hold(u) -> target, until | nil   Grounded(u) -> bool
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
enum Arg { A1 = 1 };

AirAttack* Self(lua_State* L) {
	AirAttack* r = CLuaHandle::GetHandleSynced(L) ? AirAttack::Find() : nullptr;
	if (r == nullptr) luaL_error(L, "KT1.AirAttack is off or not asked by synced code");
	return r;
}
int Int(lua_State* L, int i) { return luaL_checkint(L, i); }
int Push(lua_State* L, float v) { lua_pushnumber(L, v); return 1; }
int Yes(lua_State* L, bool v) { lua_pushboolean(L, v); return 1; }

int LCircle(lua_State* L) {
	const AirAttack* r = Self(L);
	const auto it = r->state.circles.find(Int(L, A1));
	const CUnit* u = Doors::Unit(Int(L, A1));
	if (it == r->state.circles.end() || it->second.target == AA::NONE || u == nullptr ||
		it->second.mode == static_cast<int32_t>(AA::CircleMode::Approach)) return 0;
	Push(L, static_cast<float>(it->second.target));
	Push(L, it->second.radius);   // MOV-PAR M-7: the radius drawn last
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
	static constexpr luaL_Reg DOORS[] = {{"Circle", LCircle}, {"Tracked", LTracked}, {"Hold", LHold}, {"Grounded", LGrounded}, {"Count", LCount}};
	for (const luaL_Reg& d : DOORS) LuaPushRawNamedCFunc(L, d.name, d.func);
}

} // namespace KT1
