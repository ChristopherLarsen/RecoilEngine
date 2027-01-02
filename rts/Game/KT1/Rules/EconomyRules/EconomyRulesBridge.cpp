/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 EconomyRules: Spring.KT1.EconomyRules (EconomyRulesBridge.h), the unit rules and the tech functions. Every function
// does nothing while the system is off or outside synced Lua. Each call that reaches the Core runs in the system's check
// scope; in check mode the worlds write nothing.

#include "EconomyRulesBridge.h"

#include <vector>

#include "BridgeCommon.h"
#include "Game/KT1/Core/EconomyRules/Report.h"
#include "Game/KT1/Host/Check.h"
#include "Sim/Units/Unit.h"
#include "Sim/Units/UnitDef.h"
#include "Sim/Units/UnitDefHandler.h"
#include "Sim/Units/UnitHandler.h"

namespace KT1::EconomyRules {

namespace {

// ---- unit rules

int T36Reset(lua_State* L) {
	System* system = Caller(L);
	if (system == nullptr) return 0;
	const Check::Running scope(NAME, system->Checking());
	system->ResetScouts(luaL_checkint(L, 1));
	return 0;
}

int T36Values(lua_State* L) {
	System* system = Caller(L);
	if (system == nullptr) return 0;
	luaL_checktype(L, 1, LUA_TTABLE);
	CR::T36::Values v;
	v.deployIdle = NumberField(L, 1, "deploy_idle_s");
	v.deployPack = NumberField(L, 1, "deploy_pack_s");
	v.launchDist = NumberField(L, 1, "launch_dist");
	v.floatBase = NumberField(L, 1, "float_base");
	v.floatStep = NumberField(L, 1, "float_step");
	v.exitMargin = NumberField(L, 1, "exit_margin");
	system->unitValues = v;
	system->factoryLog = TrueField(L, 1, "fac_test");
	return 0;
}

int T36Finished(lua_State* L) {
	System* system = Caller(L);
	if (system == nullptr) return 0;
	const Check::Running scope(NAME, system->Checking());
	const int unit = luaL_checkint(L, 1);
	const UnitDef* def = unitDefHandler->GetUnitDefByID(luaL_checkint(L, 2));
	CR::Point at;
	if (def == nullptr || CR::T36::KindOf(def->ident) != CR::T36::Kind::Scout) return 0;
	if (system->scoutWorld.Position(unit, at)) system->scouts.Finished(unit, at, system->scoutWorld);
	return 0;
}

int T36Destroyed(lua_State* L) {
	System* system = Caller(L);
	if (system == nullptr) return 0;
	const Check::Running scope(NAME, system->Checking());
	system->scouts.Destroyed(luaL_checkint(L, 1));
	return 0;
}

int T36FromFactory(lua_State* L) {
	System* system = Caller(L);
	if (system == nullptr) return 0;
	const Check::Running scope(NAME, system->Checking());
	system->FromFactory(luaL_checkint(L, 1), luaL_checkint(L, 2), luaL_checkint(L, 3),
		luaL_checkint(L, 4));          // DESIGN: the factory's def
	return 0;
}

int T36LuaMoves(lua_State* L) {
	System* system = Caller(L);
	if (system == nullptr || !system->Checking()) return 0;
	const int unit = luaL_checkint(L, 1);
	luaL_checktype(L, 2, LUA_TTABLE);
	std::vector<CR::Point>& moves = system->luaMoves[unit];
	moves.clear();
	const int count = static_cast<int>(lua_objlen(L, 2));
	for (int i = 1; i < count; i += 2) {      // DESIGN: pairs of x and z
		lua_rawgeti(L, 2, i);
		lua_rawgeti(L, 2, i + 1);
		moves.push_back({lua_tofloat(L, -2), lua_tofloat(L, -1)});
		lua_pop(L, 2);                        // DESIGN: the pair read
	}
	return 0;
}

int T36Frame(lua_State* L) {
	System* system = Caller(L);
	if (system == nullptr) return 0;
	const Check::Running scope(NAME, system->Checking());
	const bool checking = system->Checking();
	system->scouts.Frame(luaL_checkint(L, 1), system->unitValues, system->scoutWorld,
		[checking](const CR::T36::Seen& seen) { CR::ReportScout(seen, Reporter(checking)); });
	return 0;
}

// ---- tech

int TechReset(lua_State* L) {
	System* system = Caller(L);
	if (system == nullptr) return 0;
	const Check::Running scope(NAME, system->Checking());
	system->ResetTech();
	return 0;
}

// after an event: the best primary of the army and the def's domain
void Best(const System& system, int unit, int def, int team) {
	const CR::Tech::DefTech* d = system.tech.Def(def);
	if (d == nullptr || d->domain == CR::Tech::NO_DOMAIN) return;
	CR::ReportBest(unit, system.tech.Best(team, d->domain), Reporter(system.Checking()));
}

int TechFinished(lua_State* L) {
	System* system = Caller(L);
	if (system == nullptr) return 0;
	const Check::Running scope(NAME, system->Checking());
	const int unit = luaL_checkint(L, 1);
	const int def = luaL_checkint(L, 2);
	const int team = luaL_checkint(L, 3);
	system->tech.Add(unit, def, team);
	Best(*system, unit, def, team);
	return 0;
}

int TechDestroyed(lua_State* L) {
	System* system = Caller(L);
	if (system == nullptr) return 0;
	const Check::Running scope(NAME, system->Checking());
	const int unit = luaL_checkint(L, 1);
	const int def = luaL_checkint(L, 2);
	const int team = luaL_checkint(L, 3);
	system->tech.Drop(unit, def, team);
	Best(*system, unit, def, team);
	return 0;
}

int TechGiven(lua_State* L) {
	System* system = Caller(L);
	if (system == nullptr) return 0;
	const Check::Running scope(NAME, system->Checking());
	const int unit = luaL_checkint(L, 1);
	const int def = luaL_checkint(L, 2);
	const int newTeam = luaL_checkint(L, 3);
	system->tech.Drop(unit, def, luaL_checkint(L, 4));   // DESIGN: the old team
	const CUnit* u = unitHandler.GetUnit(unit);
	if (u != nullptr && !u->beingBuilt) system->tech.Add(unit, def, newTeam);
	Best(*system, unit, def, newTeam);
	return 0;
}

int TechFrozen(lua_State* L) {
	System* system = Caller(L);
	if (system == nullptr) return 0;
	const Check::Running scope(NAME, system->Checking());
	const int unit = lua_isnumber(L, 1) ? lua_toint(L, 1) : CR::NONE;
	const bool frozen = system->Frozen(unit);
	CR::ReportFrozen(unit, frozen, Reporter(system->Checking()));
	lua_pushboolean(L, frozen);
	return 1;
}

int TechNeeded(lua_State* L) {
	System* system = Caller(L);
	if (system == nullptr) return 0;
	const int unit = luaL_checkint(L, 1);
	if (system->Frozen(unit))
		lua_pushnumber(L, system->tech.Tier(unitHandler.GetUnit(unit)->unitDef->id));
	else
		lua_pushnil(L);   // one value either way, as GG.Tech.NeededTier gives
	return 1;
}

int TechBest(lua_State* L) {
	System* system = Caller(L);
	if (system == nullptr) return 0;
	const int team = luaL_checkint(L, 1);
	const int domain = lua_isstring(L, 2) ? system->tech.Domain(lua_tostring(L, 2)) : CR::Tech::NO_DOMAIN;
	lua_pushnumber(L, system->tech.Best(team, domain));
	return 1;
}

int TechAllow(lua_State* L) {
	System* system = Caller(L);
	if (system == nullptr) return 0;
	const Check::Running scope(NAME, system->Checking());
	const int builder = luaL_checkint(L, 1);
	const bool allowed = CR::Tech::Start(system->Frozen(builder), lua_toboolean(L, 2) != 0, system->upgrades.Find(builder) != nullptr).allow;
	CR::ReportCreationAnswer(builder, allowed, Reporter(system->Checking()));
	lua_pushboolean(L, allowed);
	return 1;
}

} // namespace

void PushEconomyRulesBridge(lua_State* L) {
	LuaPushRawNamedCFunc(L, "T36Reset", T36Reset);
	LuaPushRawNamedCFunc(L, "T36Values", T36Values);
	LuaPushRawNamedCFunc(L, "T36Finished", T36Finished);
	LuaPushRawNamedCFunc(L, "T36Destroyed", T36Destroyed);
	LuaPushRawNamedCFunc(L, "T36FromFactory", T36FromFactory);
	LuaPushRawNamedCFunc(L, "T36LuaMoves", T36LuaMoves);
	LuaPushRawNamedCFunc(L, "T36Frame", T36Frame);
	LuaPushRawNamedCFunc(L, "TechReset", TechReset);
	LuaPushRawNamedCFunc(L, "TechFinished", TechFinished);
	LuaPushRawNamedCFunc(L, "TechDestroyed", TechDestroyed);
	LuaPushRawNamedCFunc(L, "TechGiven", TechGiven);
	LuaPushRawNamedCFunc(L, "TechFrozen", TechFrozen);
	LuaPushRawNamedCFunc(L, "TechNeeded", TechNeeded);
	LuaPushRawNamedCFunc(L, "TechBest", TechBest);
	LuaPushRawNamedCFunc(L, "TechAllow", TechAllow);
	PushBuildingFunctions(L);
	PushUpgradeFunctions(L);
	PushCancelFunctions(L);
}

} // namespace KT1::EconomyRules
