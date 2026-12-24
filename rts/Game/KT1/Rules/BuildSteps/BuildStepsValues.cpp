/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 BuildSteps: the bridge's hand-ins (BuildStepsBridge.h): values, facts, resource points and the factory tables. A
// value that is not a number is an error with the key's name.

#include "BuildStepsBridge.h"

#include <cmath>

#include "BuildStepsSystem.h"
#include "Game/KT1/Core/Common/Rate.h"
#include "Lua/LuaHandle.h"
#include "Lua/LuaUtils.h"
#include "Sim/Misc/GlobalConstants.h"

namespace KT1::BuildSteps {

namespace {

constexpr int KEY = -2;       // DESIGN: lua_next's key and value slots
constexpr int VALUE = -1;     // DESIGN
constexpr int X = 1;          // DESIGN: a resource point's entries { x, z, nx, nz }
constexpr int Z = 2;          // DESIGN
constexpr int NX = 3;         // DESIGN
constexpr int NZ = 4;         // DESIGN

System* Writer(lua_State* L) { return CLuaHandle::GetHandleSynced(L) ? Live() : nullptr; }

float Number(lua_State* L, const char* key) {
	lua_getfield(L, 1, key);
	if (lua_type(L, VALUE) != LUA_TNUMBER || !std::isfinite(lua_tofloat(L, VALUE)))
		luaL_error(L, "[KT1] BuildSteps.Values: %s is not a number", key);
	const float value = lua_tofloat(L, VALUE);
	lua_pop(L, 1);
	return value;
}

// DS-000119: a value the older Lua does not hand in is 0 (no work arm gate)
float Optional(lua_State* L, const char* key) {
	lua_getfield(L, 1, key);
	const float value = lua_type(L, VALUE) == LUA_TNUMBER && std::isfinite(lua_tofloat(L, VALUE)) ? lua_tofloat(L, VALUE) : 0.0f;
	lua_pop(L, 1);
	return value;
}

constexpr float ARM_RADIANS = 3.14159265358979f / 180.0f;   // DESIGN: the data gives the arm in degrees

int Whole(lua_State* L, const char* key, int least) {
	const float value = Number(L, key);
	if (value != std::floor(value) || value < static_cast<float>(least))
		luaL_error(L, "[KT1] BuildSteps.Values: %s is not a whole number of at least %d", key, least);
	return static_cast<int>(value);
}

bool Same(CB::Values a, CB::Values b) {
	Core::Trace::Bytes one;
	Core::Trace::Bytes two;
	const auto put = [](Core::Trace::Bytes& into) { return [&into](auto& field) { into.Put(field); }; };
	a.Visit(put(one));
	b.Visit(put(two));
	const auto x = one.View();
	const auto y = two.View();
	return std::equal(x.begin(), x.end(), y.begin(), y.end());
}

int Values(lua_State* L) {
	System* system = Writer(L);
	if (system == nullptr) return 0;
	luaL_checktype(L, 1, LUA_TTABLE);
	CB::Input in = System::Change(CB::Op::Values, CB::NONE);
	CB::Values& v = in.values;
	v.settleSteps = Whole(L, "settle", 1);
	v.stepsPerSecond = Whole(L, "fps", 1);
	v.settlesPerSecond = Number(L, "tps");
	v.startHealth = Number(L, "construction_start_health");
	v.reclaimFactor = Number(L, "reclaim_rate_factor");
	v.captureFactor = Number(L, "capture_rate_factor");
	v.repairFactor = Number(L, "repair_cost_factor");
	v.unitReclaimFactor = Number(L, "unit_reclaim_rate_factor");
	v.unitReclaimMult = Number(L, "unit_reclaim_time_mult");
	v.wreckMult = Number(L, "wreck_mult");
	v.workLatency = Number(L, "work_latency");
	v.reclaimLatency = Number(L, "reclaim_latency");
	v.captureGrace = Core::Rate::Of30(Whole(L, "capture_grace", 0));   // DESIGN: in frames of 1/30 s, as the old data key
	v.exitWait = Whole(L, "exit_wait", 0);
	v.animSteps = Number(L, "anim_steps");
	v.checkS = Number(L, "check_s");
	v.restartS = Number(L, "restart_s");
	v.clearAirS = Number(L, "clear_air_s");
	v.padFree = Number(L, "pad_free");
	v.cell = Number(L, "cell");
	v.armTurn = Optional(L, "arm_turn") * ARM_RADIANS;     // DS-000119 (REQ ORD-006 v4 R2), degrees per second; 0: no arm gate
	v.armOnTarget = Optional(L, "arm_on_target") * ARM_RADIANS;
	v.armRefTick = Optional(L, "ref_tick");
	if (!Same(v, system->Core().ActiveValues())) system->Do(in);   // handed every step: kept on change
	return 0;
}

// the ids listed in field `key`
void Ids(lua_State* L, const char* key, std::vector<int32_t>& out) {
	lua_getfield(L, 1, key);
	if (lua_istable(L, VALUE)) {
		for (int i = 1;; ++i) {
			lua_rawgeti(L, VALUE, i);
			const bool id = lua_isnumber(L, VALUE);
			if (id) out.push_back(lua_toint(L, VALUE));
			lua_pop(L, 1);
			if (!id) break;
		}
	}
	lua_pop(L, 1);
}

int Facts(lua_State* L) {
	System* system = Writer(L);
	if (system == nullptr) return 0;
	luaL_checktype(L, 1, LUA_TTABLE);
	CB::Input in = System::Change(CB::Op::Facts, CB::NONE);
	Ids(L, "refused", in.facts.refused);
	Ids(L, "guard_repair", in.facts.guardRepair);
	Ids(L, "carriers", in.facts.carriers);
	Ids(L, "frozen", in.facts.frozen);
	lua_getfield(L, 1, "fixed");
	if (lua_istable(L, VALUE)) {
		for (int team = 0; team < MAX_TEAMS; ++team) {
			lua_rawgeti(L, VALUE, team);
			if (!lua_isnil(L, VALUE)) {
				if (lua_type(L, VALUE) != LUA_TNUMBER) luaL_error(L, "[KT1] BuildSteps.Facts: fixed[%d] is not a number", team);
				in.facts.fixed.emplace_back(team, lua_tofloat(L, VALUE));
			}
			lua_pop(L, 1);
		}
	}
	lua_pop(L, 1);
	system->Do(in);
	return 0;
}

float Entry(lua_State* L, int at, float fallback) {
	lua_rawgeti(L, VALUE, at);
	const float value = lua_isnumber(L, VALUE) ? lua_tofloat(L, VALUE) : fallback;
	lua_pop(L, 1);
	return value;
}

int Points(lua_State* L) {
	System* system = Writer(L);
	if (system == nullptr) return 0;
	luaL_checktype(L, 1, LUA_TTABLE);
	CB::Input in = System::Change(CB::Op::Points, CB::NONE);
	for (int i = 1;; ++i) {
		lua_rawgeti(L, 1, i);
		if (!lua_istable(L, VALUE)) {
			lua_pop(L, 1);
			break;
		}
		Core::Placement::Deposit d;
		d.x = Entry(L, X, 0);
		d.z = Entry(L, Z, 0);
		d.nx = static_cast<int>(Entry(L, NX, 0));
		d.nz = static_cast<int>(Entry(L, NZ, 0));
		in.points.push_back(d);
		lua_pop(L, 1);
	}
	system->Do(in);
	return 0;
}

// { [factory code] = { [unit code] = seconds } }: every pair of defs with those codes. Applying a pair twice is harmless
int PairHolds(lua_State* L) {
	System* system = Writer(L);
	if (system == nullptr) return 0;
	luaL_checktype(L, 1, LUA_TTABLE);
	for (lua_pushnil(L); lua_next(L, 1) != 0; lua_pop(L, 1)) {
		if (lua_type(L, KEY) != LUA_TSTRING || !lua_istable(L, VALUE)) continue;
		const std::string factory = lua_tostring(L, KEY);
		const int inner = lua_gettop(L);
		for (lua_pushnil(L); lua_next(L, inner) != 0; lua_pop(L, 1)) {
			if (lua_type(L, KEY) != LUA_TSTRING) continue;
			if (lua_type(L, VALUE) != LUA_TNUMBER)
				luaL_error(L, "[KT1] BuildSteps.PairHolds: %s / %s is not a number", factory.c_str(), lua_tostring(L, KEY));
			for (const int f : system->DefsOfCode(factory)) {
				for (const int u : system->DefsOfCode(lua_tostring(L, KEY))) {
					CB::Input in = System::Change(CB::Op::PairHold, f);
					in.def = u;
					in.value = lua_tofloat(L, VALUE);
					system->Do(in);        // keyed by the pair: the order of the tables does not matter
				}
			}
		}
	}
	return 0;
}

int IdealClears(lua_State* L) {
	System* system = Writer(L);
	if (system == nullptr) return 0;
	luaL_checktype(L, 1, LUA_TTABLE);
	for (lua_pushnil(L); lua_next(L, 1) != 0; lua_pop(L, 1)) {
		if (lua_type(L, KEY) != LUA_TSTRING) continue;
		if (lua_type(L, VALUE) != LUA_TNUMBER)
			luaL_error(L, "[KT1] BuildSteps.IdealClears: %s is not a number", lua_tostring(L, KEY));
		const int def = system->DefOfName(lua_tostring(L, KEY));
		if (def == CB::NONE) continue;
		CB::Input in = System::Change(CB::Op::IdealClear, def);
		in.value = lua_tofloat(L, VALUE);
		system->Do(in);
	}
	return 0;
}

} // namespace

void PushValueFunctions(lua_State* L) {
	const luaL_Reg functions[] = {{"Values", Values}, {"Facts", Facts}, {"Points", Points}, {"PairHolds", PairHolds},
		{"IdealClears", IdealClears}};
	for (const luaL_Reg& f : functions) LuaPushRawNamedCFunc(L, f.name, f.func);
}

} // namespace KT1::BuildSteps
