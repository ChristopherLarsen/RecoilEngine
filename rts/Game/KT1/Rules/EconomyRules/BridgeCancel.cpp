/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 EconomyRules: Spring.KT1.EconomyRules (EconomyRulesBridge.h), the cancel and decay functions. Every function does
// nothing while the system is off or outside synced Lua. Each call that reaches the Core runs in the system's check
// scope. CancelConfirm removes a unit from inside the call: its call-ins come back here before it returns.

#include "EconomyRulesBridge.h"

#include <optional>
#include <string_view>
#include <vector>

#include "BridgeCommon.h"
#include "Game/KT1/Core/Common/Rate.h"
#include "Game/KT1/Core/EconomyRules/Report.h"
#include "Game/KT1/Host/Check.h"
#include "Sim/Units/UnitHandler.h"

namespace KT1::EconomyRules {

namespace {

namespace CC = Core::EconomyRules::Cancel;

constexpr int SHIFT_AT = 5;   // DESIGN: CancelCommand's arguments
constexpr int CTRL_AT = 6;    // DESIGN
constexpr int ALT_AT = 7;     // DESIGN

// the numbers of a table's list
std::vector<CR::UnitId> List(lua_State* L, int at) {
	luaL_checktype(L, at, LUA_TTABLE);
	std::vector<CR::UnitId> out;
	const int count = static_cast<int>(lua_objlen(L, at));
	for (int i = 1; i <= count; ++i) {
		lua_rawgeti(L, at, i);
		if (lua_isnumber(L, -1)) out.push_back(lua_toint(L, -1));
		lua_pop(L, 1);
	}
	return out;
}

int CancelReset(lua_State* L) {
	System* system = Caller(L);
	if (system == nullptr) return 0;
	const Check::Running scope(NAME, system->Checking());
	luaL_checktype(L, 1, LUA_TTABLE);
	CC::Settings s;
	s.decayPerSecond = NumberField(L, 1, "decay");
	s.decaySteps = static_cast<float>(Core::Rate::Of30(static_cast<int>(NumberField(L, 1, "decay_frames"))));   // frames of 30 a second
	s.stepsPerSecond = NumberField(L, 1, "fps");
	s.confirmSteps = Core::Rate::Of30(static_cast<int>(NumberField(L, 1, "confirm_frames")));   // the same
	s.takeShift = static_cast<int>(NumberField(L, 1, "shift"));
	s.takeCtrl = static_cast<int>(NumberField(L, 1, "ctrl"));
	if (!(s.stepsPerSecond > 0)) luaL_error(L, "Spring.KT1.EconomyRules.CancelReset: fps must be positive");
	system->ResetCancels(s);
	return 0;
}

int CancelCreated(lua_State* L) {
	System* system = Caller(L);
	if (system == nullptr) return 0;
	const Check::Running scope(NAME, system->Checking());
	system->cancels.Created(luaL_checkint(L, 1), luaL_checkint(L, 2), system->cancelWorld);
	return 0;
}

int CancelFinished(lua_State* L) {
	System* system = Caller(L);
	if (system == nullptr) return 0;
	const Check::Running scope(NAME, system->Checking());
	system->cancels.Finished(luaL_checkint(L, 1), system->cancelWorld);
	return 0;
}

int CancelDestroyed(lua_State* L) {
	System* system = Caller(L);
	if (system == nullptr) return 0;
	const Check::Running scope(NAME, system->Checking());
	system->cancels.Destroyed(luaL_checkint(L, 1));
	return 0;
}

int CancelCommand(lua_State* L) {
	System* system = Caller(L);
	if (system == nullptr) return 0;
	const Check::Running scope(NAME, system->Checking());
	const int factory = luaL_checkint(L, 1);
	const int def = luaL_checkint(L, 2);
	const int command = luaL_checkint(L, 3);                       // DESIGN: the third argument
	const bool right = lua_toboolean(L, 4) != 0;                   // DESIGN: the fourth argument
	const CR::UnitId item = system->cancels.Command(factory, def, command, right, lua_toboolean(L, SHIFT_AT) != 0,
		lua_toboolean(L, CTRL_AT) != 0, lua_toboolean(L, ALT_AT) != 0, system->cancelWorld);
	CR::ReportMark(factory, item, Reporter(system->Checking()));
	if (item == CR::NONE) lua_pushnil(L);
	else lua_pushnumber(L, item);
	return 1;
}

int CancelConfirm(lua_State* L) {
	System* system = Caller(L);
	if (system == nullptr) return 0;
	const Check::Running scope(NAME, system->Checking());
	const int unit = luaL_checkint(L, 1);
	const CC::Outcome outcome = system->cancels.Confirm(unit, luaL_checkint(L, 2), system->cancelWorld);
	CR::ReportConfirm(unit, outcome, Reporter(system->Checking()));
	lua_pushboolean(L, outcome != CC::Outcome::NotDue);
	return 1;
}

int CancelPending(lua_State* L) {
	System* system = Caller(L);
	if (system == nullptr || !system->Checking()) return 0;
	const Check::Running scope(NAME, system->Checking());
	CR::ReportPending(system->cancels.Pending(), Reporter(system->Checking()));
	return 0;
}

int CancelDecay(lua_State* L) {
	System* system = Caller(L);
	if (system == nullptr) return 0;
	const Check::Running scope(NAME, system->Checking());
	system->cancels.Decay(List(L, 1), system->cancelWorld);
	return 0;
}

int CancelDecayBegin(lua_State* L) {
	System* system = Caller(L);
	if (system == nullptr || !system->Checking()) return 0;
	const Check::Running scope(NAME, system->Checking());
	system->cancels.DecayBegin(List(L, 1), system->cancelWorld);
	return 0;
}

int CancelDecayOne(lua_State* L) {
	System* system = Caller(L);
	if (system == nullptr || !system->Checking()) return 0;
	const Check::Running scope(NAME, system->Checking());
	system->cancels.DecayOne(luaL_checkint(L, 1), system->cancelWorld);
	return 0;
}

int CancelDecayCounts(lua_State* L) {
	System* system = Caller(L);
	if (system == nullptr || !system->Checking()) return 0;
	const Check::Running scope(NAME, system->Checking());
	CR::ReportDecayCounts(system->cancels.Unfinished(), system->cancels.Abandoned(), Reporter(system->Checking()));
	return 0;
}

int CancelNoRefund(lua_State* L) {
	System* system = Caller(L);
	if (system == nullptr) return 0;
	const Check::Running scope(NAME, system->Checking());
	const int unit = luaL_checkint(L, 1);
	const bool answer = system->cancels.NoRefund(unit);
	CR::ReportNoRefund(unit, answer, Reporter(system->Checking()));
	lua_pushboolean(L, answer);
	return 1;
}

int CancelForget(lua_State* L) {
	System* system = Caller(L);
	if (system == nullptr) return 0;
	const Check::Running scope(NAME, system->Checking());
	system->cancels.Forget(luaL_checkint(L, 1));
	return 0;
}

// on: GG.EcoCancel.Credit. In check mode the Lua's Credit is mirrored by CancelStore and CancelCount
int CancelCredit(lua_State* L) {
	System* system = Caller(L);
	if (system == nullptr || system->Checking()) return 0;
	const Check::Running scope(NAME, false);
	const int team = luaL_checkint(L, 1);
	system->cancels.Credit(team, luaL_checkfloat(L, 2), luaL_checkfloat(L, 3), system->cancelWorld);   // DESIGN: m, e
	return 0;
}

int CancelStore(lua_State* L) {
	System* system = Caller(L);
	if (system == nullptr || !system->Checking()) return 0;
	const Check::Running scope(NAME, system->Checking());
	const int team = luaL_checkint(L, 1);
	const int resource = luaL_checkint(L, 2);
	system->cancels.CreditStore(team, resource, luaL_checkfloat(L, 3), system->cancelWorld);   // DESIGN: argument 3
	return 0;
}

int CancelCount(lua_State* L) {
	System* system = Caller(L);
	if (system == nullptr) return 0;
	const Check::Running scope(NAME, system->Checking());
	const int team = luaL_checkint(L, 1);
	system->cancels.Count(team, luaL_checkfloat(L, 2), luaL_checkfloat(L, 3), system->cancelWorld);   // DESIGN: m, e
	return 0;
}

int CancelRefundUnit(lua_State* L) {
	System* system = Caller(L);
	if (system == nullptr) return 0;
	const Check::Running scope(NAME, system->Checking());
	const int unit = luaL_checkint(L, 1);
	// check: the Lua's Credit is mirrored on its own, so nothing is paid here
	const CC::UnitRefund r = system->cancels.RefundUnit(unit, lua_toboolean(L, 2) != 0, !system->Checking(),
		system->cancelWorld);
	CR::ReportUnitRefund(unit, r, Reporter(system->Checking()));
	lua_pushboolean(L, r.answer);
	return 1;
}

int CancelSite(lua_State* L) {
	System* system = Caller(L);
	if (system == nullptr) return 0;
	const Check::Running scope(NAME, system->Checking());
	const int unit = luaL_checkint(L, 1);
	std::optional<int> team;
	if (lua_isnumber(L, 2)) team = lua_toint(L, 2);
	// as the Lua, which indexes UnitDefs with nothing when there is neither a unit nor a team
	if (!team && !system->cancelWorld.Valid(unit)) luaL_error(L, "Spring.KT1.EconomyRules.CancelSite: no such unit");
	const bool answer = system->cancels.CancelSite(unit, team, lua_toboolean(L, 3) != 0,   // DESIGN: argument 3
		system->cancelWorld);
	CR::ReportSite(unit, answer, Reporter(system->Checking()));
	lua_pushboolean(L, answer);
	return 1;
}

int CancelFlag(lua_State* L) {
	System* system = Caller(L);
	if (system == nullptr) return 0;
	const std::string_view name = luaL_checkstring(L, 1);
	const CC::Flag flag = name == "abandoned" ? CC::Flag::Abandoned
		: (name == "cancelled" ? CC::Flag::Cancelled : CC::Flag::FactoryCancel);
	if (lua_isnumber(L, 2) && system->cancels.Has(flag, lua_toint(L, 2))) lua_pushboolean(L, true);
	else lua_pushnil(L);
	return 1;
}

int CancelRefunded(lua_State* L) {
	System* system = Caller(L);
	if (system == nullptr || !lua_isnumber(L, 1)) return 0;
	const CC::Refunded* r = system->cancels.TotalOf(lua_toint(L, 1));
	if (r == nullptr) return 0;
	lua_pushnumber(L, r->m);
	lua_pushnumber(L, r->e);
	return 2;
}

} // namespace

void PushCancelFunctions(lua_State* L) {
	LuaPushRawNamedCFunc(L, "CancelReset", CancelReset);
	LuaPushRawNamedCFunc(L, "CancelCreated", CancelCreated);
	LuaPushRawNamedCFunc(L, "CancelFinished", CancelFinished);
	LuaPushRawNamedCFunc(L, "CancelDestroyed", CancelDestroyed);
	LuaPushRawNamedCFunc(L, "CancelCommand", CancelCommand);
	LuaPushRawNamedCFunc(L, "CancelConfirm", CancelConfirm);
	LuaPushRawNamedCFunc(L, "CancelPending", CancelPending);
	LuaPushRawNamedCFunc(L, "CancelDecay", CancelDecay);
	LuaPushRawNamedCFunc(L, "CancelDecayBegin", CancelDecayBegin);
	LuaPushRawNamedCFunc(L, "CancelDecayOne", CancelDecayOne);
	LuaPushRawNamedCFunc(L, "CancelDecayCounts", CancelDecayCounts);
	LuaPushRawNamedCFunc(L, "CancelNoRefund", CancelNoRefund);
	LuaPushRawNamedCFunc(L, "CancelForget", CancelForget);
	LuaPushRawNamedCFunc(L, "CancelCredit", CancelCredit);
	LuaPushRawNamedCFunc(L, "CancelStore", CancelStore);
	LuaPushRawNamedCFunc(L, "CancelCount", CancelCount);
	LuaPushRawNamedCFunc(L, "CancelRefundUnit", CancelRefundUnit);
	LuaPushRawNamedCFunc(L, "CancelSite", CancelSite);
	LuaPushRawNamedCFunc(L, "CancelFlag", CancelFlag);
	LuaPushRawNamedCFunc(L, "CancelRefunded", CancelRefunded);
}

} // namespace KT1::EconomyRules
