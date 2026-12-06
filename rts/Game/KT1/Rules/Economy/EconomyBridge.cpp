/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Economy: Spring.KT1.Economy (EconomyBridge.h). Every function does nothing while the system is off. Only synced
// Lua writes, and only synced Lua reads: the Lua's tables were its own, and they hold every army's economy.

#include "EconomyBridge.h"

#include <algorithm>

#include "EconomySystem.h"
#include "Lua/LuaHandle.h"
#include "Lua/LuaUtils.h"
#include "Sim/Misc/TeamHandler.h"
#include "Sim/Units/Unit.h"
#include "Sim/Units/UnitHandler.h"

namespace KT1::Economy {

namespace {

namespace CE = Core::Economy;

constexpr int AFTER_TEAM = 2;   // DESIGN: the Lua argument after the team

System* Reader(lua_State* L) { return CLuaHandle::GetHandleSynced(L) ? Running() : nullptr; }
System* Writer(lua_State* L) { return CLuaHandle::GetHandleSynced(L) ? Running() : nullptr; }

int Unit(lua_State* L, int at) { return luaL_checkint(L, at); }
CE::Amounts Pair(lua_State* L, int at) { return {luaL_checkfloat(L, at), luaL_checkfloat(L, at + 1)}; }

int Push(lua_State* L, float value) {
	lua_pushnumber(L, value);
	return 1;
}

int Push(lua_State* L, CE::Amounts amounts) {
	lua_pushnumber(L, amounts.m);
	lua_pushnumber(L, amounts.e);
	return 2;
}

int Step(lua_State* L) {
	System* system = Writer(L);
	if (system == nullptr) return 0;
	if (!lua_isnoneornil(L, 1)) system->Done(lua_toboolean(L, 2));
	CE::Grant grant;
	if (!system->Step(grant)) return 0;
	lua_pushliteral(L, "grant");
	lua_pushnumber(L, grant.tag);
	lua_pushnumber(L, grant.share);
	return 3;
}

int Request(lua_State* L) {
	System* system = Writer(L);
	if (system == nullptr) return 0;
	const int team = luaL_checkint(L, 1);
	const CE::Amounts amount = Pair(L, AFTER_TEAM);
	const int unit = lua_isnumber(L, 4) ? lua_toint(L, 4) : CE::NO_UNIT;
	const uint32_t handle = system->NextHandle();
	system->Request(team, amount, LUA_CONSUMER, unit, handle);
	return Push(L, static_cast<float>(handle));
}

int Gain(lua_State* L) {
	System* system = Writer(L);
	if (system == nullptr) return 0;
	const int team = luaL_checkint(L, 1);
	if (lua_isnumber(L, 2)) system->Gain(team, CE::MASS, lua_tofloat(L, 2));
	if (lua_isnumber(L, 3)) system->Gain(team, CE::ENERGY, lua_tofloat(L, 3));
	return 0;
}

float Field(lua_State* L, const char* name, float fallback) {
	lua_getfield(L, 1, name);
	const float value = lua_isnumber(L, -1) ? lua_tofloat(L, -1) : fallback;
	lua_pop(L, 1);
	return value;
}

int SetValues(lua_State* L) {
	System* system = Writer(L);
	if (system == nullptr) return 0;
	luaL_checktype(L, 1, LUA_TTABLE);
	const CE::StepValues& now = system->Core().Values();
	system->SetValues(Field(L, "power_average_window", now.powerWindowSeconds),
		Field(L, "field_restart_delay", now.fieldRestartSeconds), Field(L, "stall_restart_delay", now.stallRestartSeconds));
	lua_getfield(L, 1, "overflow_default");
	if (lua_isboolean(L, -1)) system->Facts().overflowDefault = lua_toboolean(L, -1);
	lua_pop(L, 1);
	return 0;
}

// the per-team table `name` of the facts: fn(team, true or false)
template<class Fn> void EachTeam(lua_State* L, const char* name, Fn&& fn) {
	lua_getfield(L, 1, name);
	if (lua_istable(L, -1)) {
		for (int team = 0; team < teamHandler.ActiveTeams(); ++team) {
			lua_rawgeti(L, -1, team);
			if (!lua_isnil(L, -1)) fn(team, lua_toboolean(L, -1) != 0);
			lua_pop(L, 1);
		}
	}
	lua_pop(L, 1);
}

int Facts(lua_State* L) {
	System* system = Writer(L);
	if (system == nullptr) return 0;
	luaL_checktype(L, 1, LUA_TTABLE);
	LuaFacts& facts = system->Facts();
	std::fill(facts.free.begin(), facts.free.end(), 0);
	std::fill(facts.overflow.begin(), facts.overflow.end(), -1);
	EachTeam(L, "free", [&](int team, bool on) { facts.free[team] = on; });
	EachTeam(L, "overflow", [&](int team, bool on) { facts.overflow[team] = on; });
	return 0;
}

int UnitCreated(lua_State* L) {
	System* system = Writer(L);
	const CUnit* u = unitHandler.GetUnit(Unit(L, 1));
	if (system != nullptr && u != nullptr) system->Created(*u);
	return 0;
}

int UnitFinished(lua_State* L) {
	System* system = Writer(L);
	const CUnit* u = unitHandler.GetUnit(Unit(L, 1));
	if (system != nullptr && u != nullptr) system->Finished(*u);
	return 0;
}

int UnitDestroyed(lua_State* L) {
	if (System* system = Writer(L)) system->Destroyed(Unit(L, 1));
	return 0;
}

// the setters' change: the unit is the first argument
template<class Fill> int Set(lua_State* L, CE::Op op, Fill&& fill) {
	if (System* system = Writer(L)) {
		CE::Input in = System::Change(op, Unit(L, 1));
		fill(in);
		system->Do(in);
	}
	return 0;
}

int SetBuildSpeed(lua_State* L) {
	return Set(L, CE::Op::Rate, [L](CE::Input& in) { in.rate = luaL_checkfloat(L, 2); });
}

int SetBase(lua_State* L) {
	if (System* system = Writer(L)) system->SetBase(luaL_checkint(L, 1), Pair(L, AFTER_TEAM));
	return 0;
}

int SetExtra(lua_State* L) {
	return Set(L, CE::Op::Extra, [L](CE::Input& in) { in.amount = {luaL_optfloat(L, 2, 0), luaL_optfloat(L, 3, 0)}; });
}

int SetAdjacency(lua_State* L) {
	return Set(L, CE::Op::Adjacency, [L](CE::Input& in) {
		in.factors = {luaL_checkfloat(L, 2), luaL_checkfloat(L, 3), luaL_checkfloat(L, 4)};
	});
}

int SetProductionOff(lua_State* L) {
	return Set(L, CE::Op::ProductionOff, [L](CE::Input& in) { in.on = lua_toboolean(L, 2); });
}

int SetWorkSuspended(lua_State* L) {
	return Set(L, CE::Op::WorkSuspended, [L](CE::Input& in) { in.on = lua_toboolean(L, 2); });
}

int AddUpkeep(lua_State* L) {
	return Set(L, CE::Op::Upkeep, [L](CE::Input& in) { in.amount = {luaL_optfloat(L, 2, 0), luaL_optfloat(L, 3, 0)}; });
}

int Income(lua_State* L) {
	System* system = Reader(L);
	if (system == nullptr) return 0;
	const char* resource = luaL_checkstring(L, 2);
	return Push(L, system->Core().Income(luaL_checkint(L, 1), resource[0] == 'm' ? CE::MASS : CE::ENERGY, system->World()));
}

int Rate(lua_State* L) {
	System* system = Reader(L);
	float rate = 0;
	if (system == nullptr || !system->Core().Units().Rate(Unit(L, 1), rate)) return 0;
	return Push(L, rate);
}

int BookedSettles(lua_State* L) {
	System* system = Reader(L);
	return system != nullptr ? Push(L, static_cast<float>(system->Core().Units().BookedSettles(Unit(L, 1)))) : 0;
}

int RequestedDrawn(lua_State* L) {
	System* system = Reader(L);
	return system != nullptr ? Push(L, system->Core().RequestedDrawn(luaL_checkint(L, 1))) : 0;
}

int RequestedAsked(lua_State* L) {                      // a read for the dev harness (CMB-009-I): upkeep asked also while the store is empty
	System* system = Reader(L);
	return system != nullptr ? Push(L, system->Core().RequestedAsked(luaL_checkint(L, 1), static_cast<CE::UnitId>(luaL_optint(L, 2, CE::NO_UNIT)))) : 0;
}

int OverflowGiven(lua_State* L) {
	System* system = Reader(L);
	const int team = luaL_checkint(L, 1);
	if (system == nullptr || !teamHandler.IsValidTeam(team) || !system->Core().ArmyOf(team).gave) return 0;
	return Push(L, system->Core().OverflowGiven(team));
}

int TotalDrawn(lua_State* L) {
	System* system = Reader(L);
	return system != nullptr ? Push(L, system->Core().TotalDrawn(luaL_checkint(L, 1))) : 0;
}

int PowerFraction(lua_State* L) {
	System* system = Reader(L);
	return system != nullptr ? Push(L, system->Core().PowerFraction(luaL_checkint(L, 1))) : 0;
}

int FieldScale(lua_State* L) {
	System* system = Reader(L);
	return system != nullptr ? Push(L, system->Core().FieldScale(Unit(L, 1))) : 0;
}

// the Lua's readers answer one nil where there is nothing
int Nil(lua_State* L) {
	lua_pushnil(L);
	return 1;
}

// as GG.Eco.UpkeepOn: false while the unit's work is suspended, nil without upkeep
int UpkeepOn(lua_State* L) {
	System* system = Reader(L);
	const int unit = Unit(L, 1);
	if (system == nullptr || !system->Core().Units().Valid(unit)) return Nil(L);
	const CE::UnitEconomy& u = system->Core().Units().At(unit);
	if (!u.workSuspended && !u.hasUpkeep) return Nil(L);
	lua_pushboolean(L, system->Core().Units().UpkeepOn(unit));
	return 1;
}

int UpkeepShare(lua_State* L) {
	System* system = Reader(L);
	float share = 0;
	return (system != nullptr && system->Core().Units().UpkeepShare(Unit(L, 1), share)) ? Push(L, share) : Nil(L);
}

int UpkeepEnergy(lua_State* L) {
	System* system = Reader(L);
	float energy = 0;
	return (system != nullptr && system->Core().Units().UpkeepEnergy(Unit(L, 1), energy)) ? Push(L, energy) : Nil(L);
}

int Reset(lua_State* L) {
	if (System* system = Writer(L)) system->Reset();
	return 0;
}

int Adjacency(lua_State* L) {
	System* system = Reader(L);
	if (system == nullptr) return 0;
	const CE::Factors f = system->Core().Units().Adjacency(Unit(L, 1));
	lua_pushnumber(L, f.energy);
	lua_pushnumber(L, f.mass);
	lua_pushnumber(L, f.upkeep);
	return 3;
}

} // namespace

void PushEconomyBridge(lua_State* L) {
	const luaL_Reg functions[] = {
		{"Reset", Reset}, {"Step", Step}, {"Request", Request}, {"Gain", Gain}, {"SetValues", SetValues}, {"Facts", Facts},
		{"UnitCreated", UnitCreated}, {"UnitFinished", UnitFinished}, {"UnitDestroyed", UnitDestroyed},
		{"SetBuildSpeed", SetBuildSpeed}, {"SetBase", SetBase}, {"SetExtra", SetExtra}, {"SetAdjacency", SetAdjacency},
		{"SetProductionOff", SetProductionOff}, {"SetWorkSuspended", SetWorkSuspended}, {"AddUpkeep", AddUpkeep},
		{"Income", Income}, {"Rate", Rate}, {"BookedSettles", BookedSettles}, {"RequestedDrawn", RequestedDrawn}, {"RequestedAsked", RequestedAsked},
		{"OverflowGiven", OverflowGiven}, {"TotalDrawn", TotalDrawn}, {"PowerFraction", PowerFraction},
		{"FieldScale", FieldScale}, {"UpkeepOn", UpkeepOn}, {"UpkeepShare", UpkeepShare}, {"UpkeepEnergy", UpkeepEnergy},
		{"Adjacency", Adjacency}};
	for (const luaL_Reg& f : functions) LuaPushRawNamedCFunc(L, f.name, f.func);
}

} // namespace KT1::Economy
