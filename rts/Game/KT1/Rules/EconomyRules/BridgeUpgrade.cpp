/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 EconomyRules: Spring.KT1.EconomyRules (EconomyRulesBridge.h), the upgrade functions. Every function does nothing
// while the system is off or outside synced Lua. Each call that reaches the Core runs in the system's check scope.

#include "EconomyRulesBridge.h"

#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "BridgeCommon.h"
#include "Game/KT1/Core/EconomyRules/Report.h"
#include "Game/KT1/Host/Check.h"

namespace KT1::EconomyRules {

namespace {

namespace CU = Core::EconomyRules::Upgrade;

constexpr int RIGHT_AT = 4;      // DESIGN: UpgradeCommand's arguments
constexpr int INTERNAL_AT = 5;   // DESIGN
constexpr int WANT_AT = 6;       // DESIGN
constexpr int SHIFT_AT = 7;      // DESIGN: the order's Shift (10-082 immediate upgrade); absent: no Shift

std::optional<float> MaybeFloat(lua_State* L, int at) {
	if (!lua_isnumber(L, at)) return std::nullopt;
	return lua_tofloat(L, at);
}

std::string Word(lua_State* L, int at, const char* name) {
	lua_getfield(L, at, name);
	if (!lua_isstring(L, -1)) luaL_error(L, "Spring.KT1.EconomyRules.UpgradeReset: %s is not a text", name);
	std::string text = lua_tostring(L, -1);
	lua_pop(L, 1);
	return text;
}

void Field(lua_State* L, const char* name, float value) {
	lua_pushnumber(L, value);
	lua_setfield(L, -2, name);
}

void Maybe(lua_State* L, const std::optional<float>& value) {
	if (value) lua_pushnumber(L, *value);
	else lua_pushnil(L);
}

int UpgradeReset(lua_State* L) {
	System* system = Caller(L);
	if (system == nullptr) return 0;
	const Check::Running scope(NAME, system->Checking());
	luaL_checktype(L, 1, LUA_TTABLE);
	CU::Settings s;
	s.upgradeCommand = static_cast<int>(NumberField(L, 1, "upgrade"));
	s.enhanceCommand = static_cast<int>(NumberField(L, 1, "enhance"));
	s.stepsPerSecond = NumberField(L, 1, "fps");
	s.assistRadius = NumberField(L, 1, "assist_radius");
	s.assistLook = static_cast<int>(NumberField(L, 1, "assist_look"));
	if (!(s.stepsPerSecond > 0)) luaL_error(L, "Spring.KT1.EconomyRules.UpgradeReset: fps must be positive");
	s.upgradeName = Word(L, 1, "upgrade_name");
	s.upgradeAction = Word(L, 1, "upgrade_action");
	s.upgradeTip = Word(L, 1, "upgrade_tip");
	s.enhanceName = Word(L, 1, "enhance_name");
	s.enhanceAction = Word(L, 1, "enhance_action");
	s.enhanceTip = Word(L, 1, "enhance_tip");
	system->ResetUpgrades(std::move(s));
	return 0;
}

int UpgradeCreated(lua_State* L) {
	System* system = Caller(L);
	if (system == nullptr) return 0;
	const Check::Running scope(NAME, system->Checking());
	system->upgrades.Created(luaL_checkint(L, 1), luaL_checkint(L, 2), system->upgradeWorld);
	return 0;
}

int UpgradeDestroyed(lua_State* L) {
	System* system = Caller(L);
	if (system == nullptr) return 0;
	const Check::Running scope(NAME, system->Checking());
	system->upgrades.Destroyed(luaL_checkint(L, 1));
	return 0;
}

int UpgradeTaken(lua_State* L) {
	System* system = Caller(L);
	if (system == nullptr) return 0;
	const Check::Running scope(NAME, system->Checking());
	lua_pushboolean(L, system->upgrades.Taken(luaL_checkint(L, 1), system->upgradeWorld));
	return 1;
}

int UpgradeCommand(lua_State* L) {
	System* system = Caller(L);
	if (system == nullptr) return 0;
	const Check::Running scope(NAME, system->Checking());
	const int unit = luaL_checkint(L, 1);
	const int def = luaL_checkint(L, 2);
	const int command = luaL_checkint(L, 3);   // DESIGN: the third argument
	const CU::Answer a = system->upgrades.Command(unit, def, command, lua_toboolean(L, RIGHT_AT) != 0,
		lua_toboolean(L, INTERNAL_AT) != 0, MaybeFloat(L, WANT_AT), system->upgradeWorld,
		lua_toboolean(L, SHIFT_AT) != 0);
	system->upgradeWorld.stores.clear();
	CR::ReportCommand(unit, a, Reporter(system->Checking()));
	lua_pushboolean(L, a.allowed);
	if (a.refusal != CU::Refusal::None) lua_pushstring(L, CU::Reason(a.refusal));
	else lua_pushnil(L);
	if (!a.refund) return 2;
	lua_pushnumber(L, a.refund->team);
	lua_pushnumber(L, a.refund->m);
	lua_pushnumber(L, a.refund->e);
	return 5;   // DESIGN: the answer and the refund
}

int UpgradeTask(lua_State* L) {
	System* system = Caller(L);
	if (system == nullptr) return 0;
	const CU::Task* t = system->upgrades.Find(luaL_checkint(L, 1));
	if (t == nullptr) {
		lua_pushnil(L);
		return 1;
	}
	lua_createtable(L, 0, 0);
	Field(L, "serial", static_cast<float>(t->serial));
	lua_pushstring(L, CU::KindName(t->kind));
	lua_setfield(L, -2, "kind");
	Field(L, "progress", t->progress);
	Field(L, "start", static_cast<float>(t->start));
	if (t->target != CR::NONE) Field(L, "target", static_cast<float>(t->target));
	Field(L, "work", t->work);
	Field(L, "m", t->m);
	Field(L, "e", t->e);
	if (t->chainTo) Field(L, "chainTo", *t->chainTo);
	if (t->share) Field(L, "share", *t->share);
	if (t->guardSteps > 0) {
		Field(L, "assistFrames", static_cast<float>(t->assistSteps));
		Field(L, "guardFrames", static_cast<float>(t->guardSteps));
		Field(L, "maxAssistDist", t->maxAssistDist);
	}
	return 1;
}

int UpgradeVisit(lua_State* L) {
	System* system = Caller(L);
	if (system == nullptr) return 0;
	const Check::Running scope(NAME, system->Checking());
	const int unit = luaL_checkint(L, 1);
	const bool kept = system->upgrades.Visit(unit, system->upgradeWorld) != nullptr;
	CR::ReportVisit(unit, kept, Reporter(system->Checking()));
	lua_pushboolean(L, kept);
	return 1;
}

int UpgradeAssist(lua_State* L) {
	System* system = Caller(L);
	if (system == nullptr) return 0;
	const Check::Running scope(NAME, system->Checking());
	const int unit = luaL_checkint(L, 1);
	std::vector<CR::UnitId> builders;
	system->upgrades.Assist(unit, system->upgradeWorld, builders);
	const CU::Task* t = system->upgrades.Find(unit);
	CR::ReportAssist(unit, builders, t, Reporter(system->Checking()));
	lua_createtable(L, static_cast<int>(builders.size()), 0);
	for (size_t i = 0; i < builders.size(); ++i) {
		lua_pushnumber(L, builders[i]);
		lua_rawseti(L, -2, static_cast<int>(i) + 1);
	}
	if (t == nullptr || t->guardSteps == 0) return 1;
	lua_pushnumber(L, t->assistSteps);
	lua_pushnumber(L, t->guardSteps);
	lua_pushnumber(L, t->maxAssistDist);
	return 4;   // DESIGN: the list and the three readouts
}

int UpgradeCost(lua_State* L) {
	System* system = Caller(L);
	if (system == nullptr) return 0;
	const Check::Running scope(NAME, system->Checking());
	const int unit = luaL_checkint(L, 1);
	const float rate = luaL_checkfloat(L, 2);
	CU::Cost c;
	if (!system->upgrades.CostOf(unit, rate, MaybeFloat(L, 3), system->upgradeWorld, c)) return 0;   // DESIGN: argument 3
	CR::ReportCost(unit, c, Reporter(system->Checking()));
	lua_pushnumber(L, static_cast<float>(c.serial));
	lua_pushnumber(L, c.team);
	lua_pushnumber(L, c.m);
	lua_pushnumber(L, c.e);
	lua_pushnumber(L, c.part);
	return 5;   // DESIGN: the serial, the army, the amounts and the part
}

int UpgradeGrant(lua_State* L) {
	System* system = Caller(L);
	if (system == nullptr) return 0;
	const Check::Running scope(NAME, system->Checking());
	const int unit = luaL_checkint(L, 1);
	const uint32_t serial = static_cast<uint32_t>(luaL_checkint(L, 2));
	const float part = luaL_checkfloat(L, 3);    // DESIGN: the third argument
	const float share = luaL_checkfloat(L, 4);   // DESIGN: the fourth argument
	const CU::Granted g = system->upgrades.Grant(unit, serial, part, share, system->upgradeWorld);
	CR::ReportGrant(unit, g, Reporter(system->Checking()));
	if (!g.live) return 0;
	lua_pushnumber(L, g.task.progress);
	if (!g.done) return 1;
	lua_pushstring(L, CU::KindName(g.task.kind));
	Maybe(L, g.task.chainTo);
	return 3;   // DESIGN: the progress, the kind and the chain
}

int UpgradeAfter(lua_State* L) {
	System* system = Caller(L);
	if (system == nullptr) return 0;
	const Check::Running scope(NAME, system->Checking());
	const int old = luaL_checkint(L, 1);
	const int made = lua_isnumber(L, 2) ? lua_toint(L, 2) : CR::NONE;
	const CU::Kind kind = std::string_view(luaL_checkstring(L, 3)) == CU::KindName(CU::Kind::Enhance)   // DESIGN: argument 3
		? CU::Kind::Enhance : CU::Kind::Upgrade;
	system->upgrades.After(old, made, kind, MaybeFloat(L, 4), system->upgradeWorld);   // DESIGN: the fourth argument
	return 0;
}

// check mode: before the Lua refunds, what the army's stores hold
int UpgradeStores(lua_State* L) {
	System* system = Caller(L);
	if (system == nullptr || !system->Checking()) return 0;
	system->upgradeWorld.ReadStores(luaL_checkint(L, 1));
	return 0;
}

// check mode: after the Lua's walk
int UpgradeCount(lua_State* L) {
	System* system = Caller(L);
	if (system == nullptr || !system->Checking()) return 0;
	const Check::Running scope(NAME, system->Checking());
	CR::ReportTasks(system->upgrades.Count(), Reporter(system->Checking()));
	return 0;
}

} // namespace

void PushUpgradeFunctions(lua_State* L) {
	LuaPushRawNamedCFunc(L, "UpgradeReset", UpgradeReset);
	LuaPushRawNamedCFunc(L, "UpgradeCreated", UpgradeCreated);
	LuaPushRawNamedCFunc(L, "UpgradeDestroyed", UpgradeDestroyed);
	LuaPushRawNamedCFunc(L, "UpgradeTaken", UpgradeTaken);
	LuaPushRawNamedCFunc(L, "UpgradeCommand", UpgradeCommand);
	LuaPushRawNamedCFunc(L, "UpgradeTask", UpgradeTask);
	LuaPushRawNamedCFunc(L, "UpgradeVisit", UpgradeVisit);
	LuaPushRawNamedCFunc(L, "UpgradeAssist", UpgradeAssist);
	LuaPushRawNamedCFunc(L, "UpgradeCost", UpgradeCost);
	LuaPushRawNamedCFunc(L, "UpgradeGrant", UpgradeGrant);
	LuaPushRawNamedCFunc(L, "UpgradeAfter", UpgradeAfter);
	LuaPushRawNamedCFunc(L, "UpgradeStores", UpgradeStores);
	LuaPushRawNamedCFunc(L, "UpgradeCount", UpgradeCount);
}

} // namespace KT1::EconomyRules
