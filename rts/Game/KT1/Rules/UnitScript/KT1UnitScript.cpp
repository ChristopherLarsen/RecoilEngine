/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 rule: UnitScript (version 1). The engine's own unit scripts for every roster unit: the rule holds their switch, the tick
// length and the death poses; the scripts are CKT1UnitScript and CKT1CommanderScript.
//
// Replaces:   scripts/pm_unit.lua with scripts/pm/*, m3_unit.lua, m2_builder.lua, m2_factory.lua, m1_static.lua, hum_cmd_01.lua,
//             cantor_cmd_y.lua and lib/m0_clip.lua; the gadgets kt1_unitanim.lua and pm_tick.lua. A unit made while it is on
//             has no Lua script, so the rule UnitAnim has nothing registered.
// Switch:     mod option kt1_unitscript (default off; empty with the game's marker: on)
// Config:     data/kt1/unitscript.json, the rule UnitAnim's keys
// Timer:      KT1::UnitScript
// Lua:        Spring.KT1.UnitScript.TakeDeathPose(unitID) -> rx, rz, or nothing (eco_wrecks.lua)
// Synced:     yes; saved (Persist::Saved): the tick length and the death poses. Each script saves its own state with its unit.
// Doc:        game-build docs/engine/rules/unitscript.md

#include <algorithm>
#include <cmath>
#include <map>
#include <utility>

#include "Game/KT1/Core/Registry/SaveChunks.h"
#include "Game/KT1/Core/UnitScript/Shots.h"
#include "Game/KT1/Data/Config.h"
#include "Game/KT1/KT1Register.h"
#include "Game/KT1/KT1Registry.h"
#include "Game/KT1/Rules/UnitScript/UnitScript.h"
#include "Game/KT1/Rules/UnitScript/UnitScriptApi.h"
#include "Lua/LuaHandle.h"
#include "Lua/LuaUtils.h"
#include "Sim/Units/Unit.h"
#include "Sim/Units/UnitHandler.h"
#include "System/TimeProfiler.h"

namespace KT1 {
namespace {

constexpr const char* NAME = "UnitScript";
constexpr int COUNT_EVERY = 15;   // PARITY: pm_tick.lua UPDATE_EVERY, frames between counts of the units alive

class UnitScriptRule final : public Rule {
public:
	UnitScriptRule() : Rule({NAME, 1, true, "scripts/pm_unit.lua, pm/*, m3_unit.lua, m2_*, m1_static.lua, the command unit scripts", false,
		false, false, Core::Registry::Persist::Saved}) {}

	static UnitScriptRule* Self() { return static_cast<UnitScriptRule*>(Registry::Get().Find(NAME)); }

	Data::Report ReadConfig(std::string_view text, Data::Strictness strictness) override {
		return Data::ParseInto(text, strictness, config);
	}
	void Start() override {
		CTimeProfiler::RegisterTimer("KT1::UnitScript");
		poses.clear();
		Count();
	}
	void GameFrame(int frame) override { if (frame % COUNT_EVERY == 0) Count(); }
	void Count() {
		constexpr float MS = 1000;   // DESIGN: milliseconds per second
		units = static_cast<int>(unitHandler.GetActiveUnits().size());
		tickMs = Core::UnitScript::TickMs(units, std::max(1, config.fullUnits), static_cast<int>(std::lround(config.maxTickS * MS)));
	}
	uint32_t SaveVersion() const override { return 1; }
	void Save(Core::Registry::Writer& w) const override {
		w.I32(units);
		w.I32(tickMs);
		w.U32(static_cast<uint32_t>(poses.size()));
		for (const auto& [id, p] : poses) { w.I32(id); w.F32(p.first); w.F32(p.second); }
	}
	bool Load(Core::Registry::Reader& r, uint32_t version) override {
		poses.clear();
		if (version != SaveVersion()) return false;
		units = r.I32();
		tickMs = r.I32();
		constexpr size_t EACH = 12;   // DESIGN: the bytes of one saved pose
		const uint32_t n = r.U32();
		if (!r.Fits(n, EACH)) return false;
		for (uint32_t i = 0; i < n; ++i) {
			const int32_t id = r.I32();
			const float rx = r.F32();
			poses[id] = {rx, r.F32()};
		}
		return r.Ok();
	}
	void PushLua(lua_State* L) override {
		LuaPushRawNamedCFunc(L, "TakeDeathPose", LTakeDeathPose);
		LuaPushRawNamedCFunc(L, "Probe", LProbe);
	}
	// Spring.KT1.UnitScript.Probe(unitID): a table of the native script's state (the ANM acceptance driver), or nil
	static int LProbe(lua_State* L) {
		const CUnit* u = unitHandler.GetUnit(luaL_checkint(L, 1));
		const CKT1UnitScript* us = u != nullptr ? dynamic_cast<const CKT1UnitScript*>(u->script) : nullptr;
		if (us == nullptr) return 0;
		us->Probe(L);
		return 1;
	}
	static int LTakeDeathPose(lua_State* L) {
		float rx = 0, rz = 0;
		if (!CLuaHandle::GetHandleSynced(L) || !UnitScripts::TakeDeathPose(luaL_checkint(L, 1), rx, rz)) return 0;
		lua_pushnumber(L, rx);
		lua_pushnumber(L, rz);
		return 2;
	}

	UnitAnimConfig config;
	int units = 0, tickMs = 100;                              // DESIGN: the 100 ms tick
	std::map<int32_t, std::pair<float, float>> poses;         // by unit id, until its wreck takes it
};

} // namespace

namespace UnitScripts {

bool On() {
	const Rule* r = UnitScriptRule::Self();
	return r != nullptr && r->SwitchMode() == Rule::Mode::On;
}
const UnitAnimConfig& Config() { return UnitScriptRule::Self()->config; }
int TickMs() { return UnitScriptRule::Self()->tickMs; }
int UnitCount() { return UnitScriptRule::Self()->units; }
void SetDeathPose(int32_t unit, float rx, float rz) { UnitScriptRule::Self()->poses[unit] = {rx, rz}; }
void ClearDeathPose(int32_t unit) { UnitScriptRule::Self()->poses.erase(unit); }
bool TakeDeathPose(int32_t unit, float& rx, float& rz) {
	UnitScriptRule* r = UnitScriptRule::Self();
	const auto it = r->poses.find(unit);
	if (it == r->poses.end()) return false;
	rx = it->second.first;
	rz = it->second.second;
	r->poses.erase(it);
	return true;
}
bool ProductBay(const CUnit& maker, float3& at, bool& open) {
	const CKT1UnitScript* us = dynamic_cast<const CKT1UnitScript*>(maker.script);
	return us != nullptr && us->ProductBay(at, open);
}

} // namespace UnitScripts

// ORDER: 1510, after UnitAnim (1500), whose units it takes over
KT1_REGISTER_SYSTEM(UnitScript, 1510, UnitScriptRule)

} // namespace KT1
