/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Wrecks: Spring.KT1.Wrecks (WrecksBridge.h). Every function does nothing while the system is off or outside synced
// Lua. Each call that reaches the Core runs in the system's check scope; in check mode the world writes nothing.

#include "WrecksBridge.h"

#include <utility>
#include <vector>

#include "Game/KT1/Rules/MatchFreeze/MatchFreezeApi.h"
#include "Game/KT1/Core/Wrecks/WrecksReport.h"
#include "Game/KT1/Host/Check.h"
#include "Lua/LuaHandle.h"
#include "Lua/LuaUtils.h"
#include "Sim/Misc/GlobalSynced.h"
#include "WrecksSystem.h"

namespace KT1::Wrecks {

namespace {

// the running system, for synced Lua
System* Caller(lua_State* L) {
	if (!CLuaHandle::GetHandleSynced(L)) return nullptr;
	System* system = Running();
	if (system == nullptr) return nullptr;
	const Check::Running scope(NAME, system->Checking());
	system->EnsureReady();
	return system;
}

auto Reporter(const System& system) {
	return [checking = system.Checking()](const char* column, int id, int index, int count, float value) {
		Give(checking, column, id, index, count, value);
	};
}

// a named field of the table at `at`; unset: absent
std::optional<float> Field(lua_State* L, int at, const char* name) {
	lua_getfield(L, at, name);
	std::optional<float> out;
	if (lua_isnumber(L, -1)) out = lua_tofloat(L, -1);
	lua_pop(L, 1);
	return out;
}

float Needed(lua_State* L, int at, const char* name) {
	const std::optional<float> value = Field(L, at, name);
	if (!value) luaL_error(L, "Spring.KT1.Wrecks.Values: eco.%s is not a number", name);
	return value.value_or(0);
}

bool Truthy(lua_State* L, int at, const char* name) {
	lua_getfield(L, at, name);
	const bool value = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	return value;
}

void ReadEco(lua_State* L, int at, CW::Values& v) {
	v.eco = true;
	v.massFactor = Needed(L, at, "wreck_mass_factor");
	v.energyFactor = Needed(L, at, "wreck_energy_factor");
	v.healthFactor = Needed(L, at, "wreck_health_factor");
	v.overkillLimit = Needed(L, at, "wreck_overkill_limit");
	v.minBuilt = Needed(L, at, "wreck_min_fraction_built");
	v.delay = Needed(L, at, "wreck_delay");
	v.waterFactor = Field(L, at, "wreck_water_factor");
	lua_getfield(L, at, "wreck_tier_factor");
	if (!lua_istable(L, -1)) luaL_error(L, "Spring.KT1.Wrecks.Values: eco.wreck_tier_factor is not a table");
	for (int tier = 1;; ++tier) {
		lua_rawgeti(L, -1, tier);
		const bool number = lua_isnumber(L, -1) != 0;
		if (number) v.tierFactor.push_back(lua_tofloat(L, -1));
		lua_pop(L, 1);
		if (!number) break;
	}
	lua_pop(L, 1);
}

int Reset(lua_State* L) {
	if (!CLuaHandle::GetHandleSynced(L)) return 0;
	System* system = Running();
	if (system == nullptr) return 0;
	const Check::Running scope(NAME, system->Checking());
	system->Reset(luaL_checkboolean(L, 1), luaL_checkfloat(L, 2));
	return 0;
}

int SetValues(lua_State* L) {
	System* system = Caller(L);
	if (system == nullptr) return 0;
	luaL_checktype(L, 1, LUA_TTABLE);
	CW::Values v;
	lua_getfield(L, 1, "eco");
	if (lua_istable(L, -1)) ReadEco(L, lua_gettop(L), v);
	lua_pop(L, 1);
	v.landDeathDelay = Field(L, 1, "land_delay");
	v.deathDelay = Field(L, 1, "death_delay");
	v.deathTicks = Field(L, 1, "ticks");
	v.shipDelay = Field(L, 1, "ship_s");
	system->Core().SetValues(std::move(v));
	return 0;
}

int UnitDamaged(lua_State* L) {
	System* system = Caller(L);
	if (system == nullptr) return 0;
	const Check::Running scope(NAME, system->Checking());
	const int unit = luaL_checkint(L, 1);
	const CW::Hit hit = system->Core().Damaged(unit, luaL_checkfloat(L, 2), lua_toboolean(L, 3) != 0, system->World());
	CW::ReportHit(unit, hit, Reporter(*system));
	return 0;
}

CW::Cargo ReadCargo(lua_State* L, int at) {
	CW::Cargo cargo;
	if (!lua_istable(L, at)) return cargo;
	cargo.kind = CW::Cargo::Kind::Plain;
	if (Truthy(L, at, "none")) {
		cargo.kind = CW::Cargo::Kind::None;
	} else if (Truthy(L, at, "hold")) {
		cargo.kind = CW::Cargo::Kind::Hold;
	} else if (const std::optional<float> x = Field(L, at, "x")) {
		cargo.kind = CW::Cargo::Kind::At;
		cargo.x = *x;
		cargo.z = Field(L, at, "z").value_or(0);
	}
	return cargo;
}

int Died(lua_State* L) {
	System* system = Caller(L);
	if (system == nullptr) return 0;
	const Check::Running scope(NAME, system->Checking());
	CW::Death death;
	death.unit = luaL_checkint(L, 1);
	death.def = luaL_checkint(L, 2);
	death.frame = gs->GetLuaSimFrame();
	death.noWreck = lua_toboolean(L, 3) != 0;
	death.inFactory = lua_toboolean(L, 4) != 0;
	death.noOverkill = lua_toboolean(L, 5) != 0;
	death.cargo = ReadCargo(L, 6);              // DESIGN: Died's sixth argument
	const CW::Result result = system->Core().Died(death, system->World());
	CW::ReportDeath(death.unit, result, Reporter(*system));
	if (result.outcome == CW::Outcome::Pending) lua_pushliteral(L, "pending");
	else if (result.outcome == CW::Outcome::Held) lua_pushliteral(L, "held");
	else lua_pushliteral(L, "none");
	const char* reason = CW::Reason(result.outcome);
	if (reason != nullptr) lua_pushstring(L, reason);
	else lua_pushnil(L);
	lua_pushboolean(L, result.usedNoOverkill);
	return 3;
}

int Release(lua_State* L) {
	System* system = Caller(L);
	if (system == nullptr) return 0;
	const Check::Running scope(NAME, system->Checking());
	CW::Wreck wreck;
	const bool released = system->Core().Release(luaL_checkint(L, 1), luaL_checkfloat(L, 2), luaL_checkfloat(L, 3),
		luaL_checkfloat(L, 4), luaL_checkint(L, 5), system->World(), wreck);
	if (released) CW::ReportRelease(wreck, Reporter(*system));
	lua_pushboolean(L, released);
	return 1;
}

int Drop(lua_State* L) {
	System* system = Caller(L);
	if (system == nullptr) return 0;
	const int unit = luaL_checkint(L, 1);
	const bool dropped = system->Core().Drop(unit);
	if (dropped) Give(system->Checking(), "dropped", unit, 0, 0, 1.0f);
	lua_pushboolean(L, dropped);
	return 1;
}

void SetNumber(lua_State* L, const char* name, float value) {
	lua_pushnumber(L, value);
	lua_setfield(L, -2, name);
}

void SetFlag(lua_State* L, const char* name, bool value) {
	lua_pushboolean(L, value);
	lua_setfield(L, -2, name);
}

void PushPlaced(lua_State* L, const CW::Placed& p) {
	lua_newtable(L);
	SetNumber(L, "unit", static_cast<float>(p.wreck.unit));
	SetNumber(L, "feature", static_cast<float>(p.feature));
	SetNumber(L, "m", p.wreck.metal);
	SetNumber(L, "e", p.wreck.energy);
	SetNumber(L, "h", p.wreck.health);
	SetNumber(L, "overkill", p.wreck.overkill);
	SetFlag(L, "water", p.wreck.water);
	SetFlag(L, "posed", p.posed);
	if (!p.posed) return;
	SetNumber(L, "rx", p.laid[0]);
	SetNumber(L, "ry", p.laid[1]);
	SetNumber(L, "rz", p.laid[2]);                 // DESIGN (engine order): pitch, yaw, roll
	SetNumber(L, "read_x", p.readBack[0]);
	SetNumber(L, "read_z", p.readBack[2]);         // DESIGN (engine order)
}

// Made(unit) -> "none" | "held", reason; or "placed", its record (development gadgets)
int Made(lua_State* L) {
	System* system = Caller(L);
	if (system == nullptr) return 0;
	const System::Made* m = system->MadeOf(luaL_checkint(L, 1));
	if (m == nullptr) return 0;
	if (!m->why.empty()) {
		lua_pushstring(L, m->why == "held" ? "held" : "none");
		lua_pushstring(L, m->why.c_str());
		return 2;
	}
	lua_pushliteral(L, "placed");
	PushPlaced(L, m->placed);
	SetNumber(L, "frame", static_cast<float>(m->frame));
	if (m->pose.has) SetNumber(L, "pose_x", m->pose.rx);
	if (m->pose.has) SetNumber(L, "pose_z", m->pose.rz);
	return 2;
}

// WreckPose(feature) -> rx, ry, rz as its death left it (development gadgets)
int WreckPose(lua_State* L) {
	System* system = Caller(L);
	const CW::Angles* a = system != nullptr ? system->PoseOf(luaL_checkint(L, 1)) : nullptr;
	if (a == nullptr) return 0;
	for (const float v : *a) lua_pushnumber(L, v);
	return static_cast<int>(a->size());
}

int Step(lua_State* L) {
	System* system = Caller(L);
	if (system == nullptr) return 0;
	const Check::Running scope(NAME, system->Checking());
	system->Core().Begin(luaL_checkint(L, 1));
	const CW::Pause pause = system->Core().Next(system->World());
	switch (pause.kind) {
		case CW::Pause::Kind::Poses: {
			lua_pushliteral(L, "poses");
			lua_createtable(L, static_cast<int>(pause.features.size()), 0);
			int i = 0;
			for (const int feature : pause.features) {
				lua_pushnumber(L, feature);
				lua_rawseti(L, -2, ++i);
			}
			return 2;
		}
		case CW::Pause::Kind::Pose:
			lua_pushliteral(L, "pose");
			lua_pushnumber(L, pause.unit);
			return 2;
		case CW::Pause::Kind::Placed:
			lua_pushliteral(L, "placed");
			PushPlaced(L, pause.placed);
			return 2;
		case CW::Pause::Kind::None:
			break;
	}
	system->World().ClearLua();
	return 0;
}

// one answer of "poses": { rx, ry, rz, moving }; anything else: no pose
CW::PoseNow ReadPose(lua_State* L, int at) {
	CW::PoseNow pose;
	if (!lua_istable(L, at)) return pose;
	pose.has = true;
	for (int i = 0; i < static_cast<int>(pose.angles.size()); ++i) {
		lua_rawgeti(L, at, i + 1);
		pose.angles[i] = lua_tofloat(L, -1);
		lua_pop(L, 1);
	}
	pose.moving = Truthy(L, at, "moving");
	return pose;
}

int Poses(lua_State* L) {
	System* system = Caller(L);
	if (system == nullptr) return 0;
	const Check::Running scope(NAME, system->Checking());
	luaL_checktype(L, 1, LUA_TTABLE);
	std::vector<CW::PoseNow> answers(lua_objlen(L, 1));
	for (size_t i = 0; i < answers.size(); ++i) {
		lua_rawgeti(L, 1, static_cast<int>(i) + 1);
		answers[i] = ReadPose(L, lua_gettop(L));
		lua_pop(L, 1);
	}
	system->Core().Poses(answers, system->World());
	return 0;
}

int Pose(lua_State* L) {
	System* system = Caller(L);
	if (system == nullptr) return 0;
	const Check::Running scope(NAME, system->Checking());
	CW::DeathPose pose;
	if (lua_isnumber(L, 1)) pose = {true, lua_tofloat(L, 1), luaL_checkfloat(L, 2)};
	system->Core().Pose(pose, system->World());
	return 0;
}

int LuaMade(lua_State* L) {
	System* system = Caller(L);
	if (system == nullptr || !system->Checking()) return 0;
	LuaWreck wreck;
	wreck.unit = luaL_checkint(L, 1);
	if (lua_isnumber(L, 2)) wreck.feature = lua_toint(L, 2);
	for (int i = 0; i < static_cast<int>(wreck.read.size()); ++i) wreck.read[i] = luaL_optfloat(L, i + 3, 0.0f);   // DESIGN: after the ids
	system->World().LuaMade(wreck);
	return 0;
}

int FeatureDamaged(lua_State* L) {
	System* system = Caller(L);
	if (system == nullptr) return 0;
	const Check::Running scope(NAME, system->Checking());
	const int feature = luaL_checkint(L, 1);
	const bool byWeapon = lua_isnumber(L, 3) && lua_toint(L, 3) >= 0;
	const float damage = system->Core().FeatureDamaged(feature, MatchFreezeApi::Frozen() ? 0.0f : luaL_checkfloat(L, 2), byWeapon, system->World());
	Give(system->Checking(), "damage", feature, 0, 0, damage);
	lua_pushnumber(L, damage);
	return 1;
}

int NoWreckMark(lua_State* L) {
	System* system = Caller(L);
	if (system == nullptr) return 0;
	const Check::Running scope(NAME, system->Checking());
	system->Core().MarkNoWreck(luaL_checkint(L, 1));
	return 0;
}

int NoOverkillMark(lua_State* L) {
	System* system = Caller(L);
	if (system == nullptr) return 0;
	const Check::Running scope(NAME, system->Checking());
	system->Core().MarkNoOverkill(luaL_checkint(L, 1));
	return 0;
}

int FeatureDestroyed(lua_State* L) {
	System* system = Caller(L);
	if (system != nullptr) system->Core().FeatureDestroyed(luaL_checkint(L, 1));
	return 0;
}

} // namespace

void PushWrecksBridge(lua_State* L) {
	LuaPushRawNamedCFunc(L, "Reset", Reset);
	LuaPushRawNamedCFunc(L, "Values", SetValues);
	LuaPushRawNamedCFunc(L, "UnitDamaged", UnitDamaged);
	LuaPushRawNamedCFunc(L, "Died", Died);
	LuaPushRawNamedCFunc(L, "Release", Release);
	LuaPushRawNamedCFunc(L, "Drop", Drop);
	LuaPushRawNamedCFunc(L, "Made", Made);
	LuaPushRawNamedCFunc(L, "WreckPose", WreckPose);
	LuaPushRawNamedCFunc(L, "Step", Step);
	LuaPushRawNamedCFunc(L, "Poses", Poses);
	LuaPushRawNamedCFunc(L, "Pose", Pose);
	LuaPushRawNamedCFunc(L, "LuaMade", LuaMade);
	LuaPushRawNamedCFunc(L, "FeatureDamaged", FeatureDamaged);
	LuaPushRawNamedCFunc(L, "FeatureDestroyed", FeatureDestroyed);
	LuaPushRawNamedCFunc(L, "NoWreck", NoWreckMark);
	LuaPushRawNamedCFunc(L, "NoOverkill", NoOverkillMark);
}

} // namespace KT1::Wrecks
