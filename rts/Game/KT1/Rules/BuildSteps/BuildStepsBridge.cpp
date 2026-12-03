/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 BuildSteps: Spring.KT1.BuildSteps (BuildStepsBridge.h). Every function does nothing while the system is off or in
// check mode. Only synced Lua writes, and only synced Lua reads: the Lua's tables were its own, and they hold every
// army's builds.

#include "BuildStepsBridge.h"

#include <algorithm>

#include "BuildStepsSystem.h"
#include "Lua/LuaHandle.h"
#include "Lua/LuaUtils.h"
#include "Sim/Misc/GlobalSynced.h"
#include "Sim/Units/Unit.h"
#include "Sim/Units/UnitDef.h"
#include "Sim/Units/UnitHandler.h"

namespace KT1::BuildSteps {

namespace {

constexpr int SECOND_ARG = 2;     // DESIGN: a call's second argument
constexpr int QUEUED_ARG = 3;     // DESIGN: AllowCommand's arguments
constexpr int PARAMS_ARG = 4;     // DESIGN
constexpr int FACING_ARG = 4;     // DESIGN: AllowCreation's

System* Reader(lua_State* L) { return CLuaHandle::GetHandleSynced(L) ? Live() : nullptr; }
System* Writer(lua_State* L) { return CLuaHandle::GetHandleSynced(L) ? Live() : nullptr; }

int Id(lua_State* L, int at) { return luaL_checkint(L, at); }

int Push(lua_State* L, bool value) {
	lua_pushboolean(L, value);
	return 1;
}

int Reset(lua_State* L) {
	if (System* system = Writer(L)) system->Reset();
	return 0;
}

// the change `op` about the first argument; `other` from the second when asked
int Forward(lua_State* L, CB::Op op, bool pair) {
	if (System* system = Writer(L)) {
		CB::Input in = System::Change(op, Id(L, 1));
		if (pair) in.other = Id(L, SECOND_ARG);
		system->Do(in);
	}
	return 0;
}

int UnitFinished(lua_State* L) { return Forward(L, CB::Op::Finished, false); }
int UnitDestroyed(lua_State* L) { return Forward(L, CB::Op::Destroyed, false); }
int UnitGiven(lua_State* L) { return Forward(L, CB::Op::Given, false); }
int BuildStep(lua_State* L) { return Forward(L, CB::Op::ReclaimStep, true); }
int FeatureStep(lua_State* L) { return Forward(L, CB::Op::FeatureStep, true); }
int CaptureStep(lua_State* L) { return Forward(L, CB::Op::CaptureStep, true); }

int UnitExisting(lua_State* L) {
	System* system = Writer(L);
	const CUnit* u = unitHandler.GetUnit(Id(L, 1));
	if (system == nullptr || u == nullptr) return 0;
	CB::Input in = System::Change(CB::Op::Existing, u->id);
	in.def = u->unitDef->id;
	system->Do(in);
	return 0;
}

int UnitCreated(lua_State* L) {
	System* system = Writer(L);
	const CUnit* u = unitHandler.GetUnit(Id(L, 1));
	if (system == nullptr || u == nullptr) return 0;
	CB::Input in = System::Change(CB::Op::Created, u->id);
	in.def = u->unitDef->id;
	in.now = gs->frameNum;
	if (lua_isnumber(L, 2)) {
		in.other = lua_toint(L, 2);
		const CUnit* maker = unitHandler.GetUnit(in.other);
		in.otherDef = maker != nullptr ? maker->unitDef->id : CB::NONE;
	}
	system->Do(in);
	return 0;
}

int SetBuildSpeed(lua_State* L) {
	if (System* system = Writer(L)) {
		CB::Input in = System::Change(CB::Op::BuildSpeed, Id(L, 1));
		in.value = luaL_checkfloat(L, 2);
		system->Do(in);
	}
	return 0;
}

int AllowCommand(lua_State* L) {
	System* system = Writer(L);
	if (system == nullptr) return Push(L, true);
	CB::CommandAsk ask;
	ask.unit = Id(L, 1);
	ask.command = Id(L, SECOND_ARG);
	ask.queued = lua_toboolean(L, QUEUED_ARG);
	if (lua_istable(L, PARAMS_ARG)) {
		ask.params = static_cast<int32_t>(lua_objlen(L, PARAMS_ARG));
		for (int i = 0; i < std::min<int>(ask.params, static_cast<int>(ask.p.size())); ++i) {
			lua_rawgeti(L, PARAMS_ARG, i + 1);
			ask.p[i] = lua_tofloat(L, -1);   // KT1 lint: allow number-label the top of the stack
			lua_pop(L, 1);
		}
	}
	return Push(L, system->AllowCommand(ask));
}

int AllowCreation(lua_State* L) {
	System* system = Writer(L);
	if (system == nullptr) return Push(L, true);
	CB::CreationAsk ask;
	ask.def = Id(L, 1);
	ask.placed = lua_isnumber(L, 2);
	if (ask.placed) {
		ask.x = lua_tofloat(L, 2);
		ask.z = luaL_checkfloat(L, 3);
		ask.facing = luaL_optint(L, FACING_ARG, 0);
	}
	return Push(L, system->AllowCreation(ask));
}

const char* AwaitName(CB::Await kind) {
	switch (kind) {
		case CB::Await::Shields: return "shields";
		case CB::Await::Capture: return "capture";
		case CB::Await::Captured: return "captured";
		case CB::Await::Remove: return "remove";
		case CB::Await::Reclaimed: return "reclaimed";
		case CB::Await::Wrecks: return "wrecks";
	}
	return "";
}

void PushIds(lua_State* L, const std::vector<CB::UnitId>& ids) {
	lua_createtable(L, static_cast<int>(ids.size()), 0);
	for (size_t i = 0; i < ids.size(); ++i) {
		lua_pushnumber(L, ids[i]);
		lua_rawseti(L, -2, static_cast<int>(i) + 1);   // KT1 lint: allow number-label the table under the value
	}
}

int Step(lua_State* L) {
	System* system = Writer(L);
	CB::Pending pending;
	if (system == nullptr || !system->Step(pending)) return 0;
	lua_pushstring(L, AwaitName(pending.kind));
	if (pending.kind == CB::Await::Shields) return 1;
	if (pending.kind == CB::Await::Wrecks) {
		std::vector<CB::UnitId> ids;
		system->Core().PendingWrecks(ids);
		PushIds(L, ids);
		return 2;
	}
	lua_pushnumber(L, pending.a);
	if (pending.kind != CB::Await::Captured) return 2;
	if (pending.b == CB::NONE) lua_pushnil(L);
	else lua_pushnumber(L, pending.b);
	return 3;   // KT1 lint: allow number-label three results
}

int WreckMade(lua_State* L) {
	if (System* system = Writer(L)) {
		CB::Input in = System::Change(CB::Op::WreckMade, Id(L, 1));
		in.on = lua_isnumber(L, 2);
		if (in.on) in.other = lua_toint(L, 2);
		system->Do(in);
	}
	return 0;
}

void Field(lua_State* L, const char* name, int value) {
	if (value == CB::NONE) return;
	lua_pushnumber(L, value);
	lua_setfield(L, -2, name);   // KT1 lint: allow number-label the table under the value
}

// one event as game_eco.lua's Event() records it
void PushEvent(lua_State* L, const CB::Event& e) {
	static const char* const KINDS[] = {"built", "reclaimed", "captured", "unit_reclaimed"};
	lua_newtable(L);
	lua_pushstring(L, KINDS[static_cast<size_t>(e.kind)]);
	lua_setfield(L, -2, "kind");
	Field(L, "frame", e.step);
	switch (e.kind) {
		case CB::EventKind::Built:
			Field(L, "unit", e.unit);
			Field(L, "factory", e.other);
			break;
		case CB::EventKind::Reclaimed:
			Field(L, "feature", e.unit);
			Field(L, "builder", e.other);
			break;
		case CB::EventKind::Captured:
			Field(L, "old", e.unit);
			Field(L, "new", e.other);
			Field(L, "team", e.team);
			break;
		case CB::EventKind::UnitReclaimed:
			Field(L, "unit", e.unit);
			Field(L, "builder", e.other);
			lua_pushboolean(L, e.finished);
			lua_setfield(L, -2, "finished");
			break;
	}
}

int Events(lua_State* L) {
	System* system = Writer(L);
	if (system == nullptr) return 0;
	const std::span<const CB::Event> events = system->Core().Drain();
	if (events.empty()) return 0;
	PushEvents(L, events);
	return 1;
}

int Working(lua_State* L) {
	System* system = Reader(L);
	int target = CB::NONE;
	bool feature = false;
	if (system == nullptr || !system->Core().Working(Id(L, 1), gs->frameNum, target, feature)) return 0;
	lua_pushnumber(L, target);
	if (!feature) return 1;
	lua_pushboolean(L, true);
	return 2;
}

int Nil(lua_State* L) {
	lua_pushnil(L);
	return 1;
}

int CaptureProgress(lua_State* L) {
	System* system = Reader(L);
	float progress = 0;
	if (system == nullptr || !lua_isnumber(L, 1) || !system->Core().CaptureProgress(lua_toint(L, 1), progress)) return Nil(L);
	lua_pushnumber(L, progress);
	return 1;
}

int BuiltBy(lua_State* L) {
	System* system = Reader(L);
	const int factory = (system != nullptr && lua_isnumber(L, 1)) ? system->Core().BuiltBy(lua_toint(L, 1)) : CB::NONE;
	if (factory == CB::NONE) return Nil(L);
	lua_pushnumber(L, factory);
	return 1;
}

int SetBuiltBy(lua_State* L) {
	if (System* system = Writer(L)) {
		CB::Input in = System::Change(CB::Op::BuiltBy, Id(L, 1));
		if (lua_isnumber(L, 2)) in.other = lua_toint(L, 2);
		if (system->Core().BuiltBy(in.unit) != in.other) system->Do(in);
	}
	return 0;
}

int BuiltTargets(lua_State* L) {
	System* system = Reader(L);
	std::vector<CB::UnitId> ids;
	if (system != nullptr) system->Core().BuiltTargets(ids);
	PushIds(L, ids);
	return 1;
}

int Paid(lua_State* L) {
	System* system = Reader(L);
	CB::Amounts paid;
	if (system == nullptr || !lua_isnumber(L, 1) || !system->Core().PaidOf(lua_toint(L, 1), paid)) return 0;
	lua_pushnumber(L, paid.m);
	lua_pushnumber(L, paid.e);
	return 2;
}

int WreckMult(lua_State* L) {
	System* system = Reader(L);
	float mult = 0;
	if (system == nullptr || !lua_isnumber(L, 1) || !system->Core().WreckMult(lua_toint(L, 1), mult)) return Nil(L);
	lua_pushnumber(L, mult);
	return 1;
}

int SetWreckMult(lua_State* L) {
	if (System* system = Writer(L)) {
		CB::Input in = System::Change(CB::Op::WreckMult, Id(L, 1));
		in.on = !lua_isnoneornil(L, 2);
		if (in.on) in.value = luaL_checkfloat(L, 2);
		system->Do(in);
	}
	return 0;
}

} // namespace

void PushEvents(lua_State* L, std::span<const CB::Event> events) {
	lua_createtable(L, static_cast<int>(events.size()), 0);
	for (size_t i = 0; i < events.size(); ++i) {
		PushEvent(L, events[i]);
		lua_rawseti(L, -2, static_cast<int>(i) + 1);   // KT1 lint: allow number-label the table under the value
	}
}

void PushBuildStepsBridge(lua_State* L) {
	const luaL_Reg functions[] = {
		{"Reset", Reset}, {"UnitExisting", UnitExisting}, {"UnitCreated", UnitCreated}, {"UnitFinished", UnitFinished},
		{"UnitDestroyed", UnitDestroyed}, {"UnitGiven", UnitGiven}, {"SetBuildSpeed", SetBuildSpeed},
		{"BuildStep", BuildStep}, {"FeatureStep", FeatureStep}, {"CaptureStep", CaptureStep},
		{"AllowCommand", AllowCommand}, {"AllowCreation", AllowCreation}, {"Step", Step}, {"WreckMade", WreckMade},
		{"Events", Events}, {"Working", Working}, {"CaptureProgress", CaptureProgress}, {"BuiltBy", BuiltBy},
		{"SetBuiltBy", SetBuiltBy}, {"BuiltTargets", BuiltTargets}, {"Paid", Paid}, {"WreckMult", WreckMult},
		{"SetWreckMult", SetWreckMult}};
	for (const luaL_Reg& f : functions) LuaPushRawNamedCFunc(L, f.name, f.func);
	PushValueFunctions(L);
}

} // namespace KT1::BuildSteps
