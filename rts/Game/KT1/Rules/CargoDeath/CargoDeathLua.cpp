/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 rule CargoDeath: Spring.KT1.CargoDeath, synced callers only (ord_cargo_death.lua).
//   Defs(inside, command)  Carrier(u) -> transport | nil  NoBlast(u, weapon) -> bool  Wreck(u, weapon) -> nil | kind, x, z  Silent(u) -> bool
//   FallBegins(t) -> bool  Fall(t)  Lethal(u) -> bool  Ground(t)  RemoveStored(t) -> n  Deferred(t) -> bool  Contact(t, f, x, y, z | nothing)
//   Loaded(u, t)  Unloaded(u)  Destroyed(u)  Created(u)  Frame(f)  Notes()

#include <string>
#include <vector>

#include "Game/KT1/Host/PassDoors.h"
#include "Game/KT1/Rules/CargoDeath/CargoDeathRule.h"
#include "Game/KT1/Rules/CargoDeath/CargoKiller.h"
#include "Game/KT1/Rules/Damage/DamageApi.h"
#include "Lua/LuaHandle.h"
#include "Lua/LuaUtils.h"
#include "Sim/Units/Unit.h"

namespace KT1 {

namespace {

enum Arg { A1 = 1, A2, A3, A4, A5, A6 };

CargoDeath* Self(lua_State* L) {
	CargoDeath* r = CLuaHandle::GetHandleSynced(L) ? CargoDeath::Find() : nullptr;
	if (r == nullptr) luaL_error(L, "KT1.CargoDeath is off or not asked by synced code");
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

namespace CD = Core::CargoDeath;

std::set<int32_t> Ids(lua_State* L, int t) {
	std::set<int32_t> out;
	for (const float v : Numbers(L, t)) out.insert(static_cast<int32_t>(v));
	return out;
}
int LDefs(lua_State* L) {
	CargoDeath* r = Self(L);
	r->state.inside = Ids(L, A1);
	r->state.command = Ids(L, A2);
	return 0;
}
int LCarrier(lua_State* L) {
	const int t = Self(L)->Transporter(Int(L, A1));
	if (t == Doors::NO_UNIT) return 0;
	lua_pushnumber(L, static_cast<float>(t));
	return 1;
}
int LNoBlast(lua_State* L) {
	const CD::Fate* f = Self(L)->FateOf(Int(L, A1), luaL_optint(L, A2, 0));
	return Yes(L, f != nullptr && f->kind != CD::COMMAND);   // R2, R4, D1; R3 keeps it
}
int LWreck(lua_State* L) {
	const CD::Fate* f = Self(L)->FateOf(Int(L, A1), luaL_optint(L, A2, 0));
	if (f == nullptr) return 0;
	lua_pushnumber(L, static_cast<float>(f->kind));
	lua_pushnumber(L, f->x);
	lua_pushnumber(L, f->z);
	return 3;   // DESIGN: the values pushed
}
int LSilent(lua_State* L) {
	const CargoDeath* r = Self(L);
	const auto it = r->state.fate.find(Int(L, A1));
	return Yes(L, it != r->state.fate.end() && (it->second.kind == CD::HOLD || it->second.kind == CD::REMOVE));
}
int32_t KillerTeam(lua_State* L, int i) { return lua_isnumber(L, i) ? Int(L, i) : Doors::NO_UNIT; }
int LDamaged(lua_State* L) {   // u, paralyzer, the attacker's team or nil
	Self(L)->Struck(Int(L, A1), lua_toboolean(L, A2) != 0, KillerTeam(L, A3));
	return 0;
}
int LDied(lua_State* L) {   // u, the attacker's team or nil
	CargoDeath* r = Self(L);
	const int u = Int(L, A1);
	if (r->state.deferred.count(u) > 0) {   // R2, R8: the contact
		Core::Damage::CrashContact c;
		const bool recorded = Damage::CrashContactOf(u, c);
		r->Contact(u, recorded ? c.step : 0, recorded ? c.pos[0] : 0.0f, recorded ? c.pos[1] : 0.0f, recorded ? c.pos[2] : 0.0f, recorded);
		r->Flush();
	}
	const CUnit* carrier = Doors::Unit(u);
	const CargoKiller::Scope killer(KillerTeam(L, A2), carrier == nullptr || carrier->countsAsLost);   // one that is taken away kills nothing aboard
	r->Destroyed(u);
	return 0;
}
int LFallBegins(lua_State* L) { return Yes(L, Self(L)->FallBegins(Int(L, A1))); }
int LFall(lua_State* L) { Self(L)->Fall(Int(L, A1)); return 0; }
int LLethal(lua_State* L) { return Yes(L, Self(L)->Lethal(Int(L, A1))); }
int LGround(lua_State* L) { Self(L)->GroundKill(Int(L, A1)); return 0; }
int LRemoveStored(lua_State* L) { lua_pushnumber(L, static_cast<float>(Self(L)->RemoveStored(Int(L, A1)))); return 1; }
int LDeferred(lua_State* L) { return Yes(L, Self(L)->state.deferred.count(Int(L, A1)) > 0); }
int LContact(lua_State* L) {
	const bool recorded = !lua_isnoneornil(L, A2);
	Self(L)->Contact(Int(L, A1), luaL_optint(L, A2, 0), luaL_optfloat(L, A3, 0.0f), luaL_optfloat(L, A4, 0.0f), luaL_optfloat(L, A5, 0.0f), recorded);
	return 0;
}
int LLoaded(lua_State* L) { Self(L)->state.carrier[Int(L, A1)] = Int(L, A2); return 0; }
int LUnloaded(lua_State* L) { Self(L)->state.carrier.erase(Int(L, A1)); return 0; }
int LDestroyed(lua_State* L) { Self(L)->Destroyed(Int(L, A1)); return 0; }
int LCreated(lua_State* L) { Self(L)->Created(Int(L, A1)); return 0; }
int LFrame(lua_State* L) { Self(L)->Frame(Int(L, A1)); return 0; }
int LNotes(lua_State* L) { Self(L)->takes = true; return Doors::PushNotes(L, Self(L)->notes); }

} // namespace

void CargoDeath::Struck(int32_t unit, bool paralyzer, int32_t attackerTeam) {
	if (paralyzer || !Lethal(unit)) return;
	const CargoKiller::Scope killer(attackerTeam);
	if (Damage::CrashingSince(unit) < 0) GroundKill(unit);   // falling: FallStarted
}

bool CargoDeath::PassHit(const std::string&, const Blow& hit) {
	Struck(hit.unit, hit.paralyzer, hit.attacker != NONE_THERE ? hit.attackerTeam : Doors::NO_UNIT);
	Flush();
	return true;
}

int CargoDeath::PassCallIn(const std::string&, const std::string& callin, lua_State* L, int first) {
	const int n = PassDoors::Answer(L, first, callin, {{"UnitDamaged", LDamaged, {0, 4, 9}}, {"UnitLoaded", LLoaded, {0, 3}}, {"UnitUnloaded", LUnloaded, {0}},   // DESIGN: the call-ins' arguments
		{"UnitDestroyed", LDied, {0, 5}}, {"UnitCreated", LCreated, {0}}});
	Flush();
	return n;
}

void CargoDeath::PushLua(lua_State* L) {
	static constexpr luaL_Reg DOORS[] = {{"Defs", LDefs}, {"Carrier", LCarrier}, {"NoBlast", LNoBlast}, {"Wreck", LWreck}, {"Silent", LSilent}, {"FallBegins", LFallBegins}, {"Fall", LFall}, {"Lethal", LLethal}, {"Ground", LGround}, {"RemoveStored", LRemoveStored}, {"Deferred", LDeferred}, {"Contact", LContact}, {"Loaded", LLoaded}, {"Unloaded", LUnloaded}, {"Destroyed", LDestroyed}, {"Created", LCreated}, {"Frame", LFrame}, {"Notes", LNotes}};
	for (const luaL_Reg& d : DOORS) LuaPushRawNamedCFunc(L, d.name, d.func);
}

} // namespace KT1
