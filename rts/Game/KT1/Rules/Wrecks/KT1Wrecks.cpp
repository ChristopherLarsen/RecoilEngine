/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 rule: Wrecks (version 1). Whether a dying unit leaves a wreck, its mass, energy and health, the delay before it
// appears, cargo wrecks held for a transport's contact, the pose a death left it in, and damage shrinking its value
// (REQ ECO-009, ORD-014).
//
// Replaces:   eco_wrecks (the gadget stays as the stub that forwards its call-ins, hands in what only Lua knows and drives
//             Step: the cargo's fate, the marks of other gadgets, the death poses and the wreck physics stay Lua)
// Switch:     mod option kt1_wrecks = 0 / 1 / check; unset: the family's kt1_fam_econ. On needs kt1_economy on
//             (families/ECON.md section 3)
// Config:     data/kt1/wrecks.json (Core/Wrecks/WrecksConfig.h has the keys, defaults and labels). Read from it: the pose
//             times, and explosion_damage_scale until the gadget hands it in. The other values are the Lua's, handed in at
//             each death
// Phase:      none of its own: Spring.KT1.Wrecks.*, at eco_wrecks' place in the gadget chain
// State:      per unit and feature, one DueWheel (Core/Wrecks/Book.h)
// Saved game: Persist::Saved (LUA-FREE H06), Core/Wrecks/WrecksSave.h: the book between two passes (values, rate fix and
//             damage scale as the Lua handed them in, last hits, held and waiting wrecks, marks, what each death made, posed
//             wrecks). Rebuilt, not saved: the def facts, the pose times, the step rate, the due wheel. A load in check
//             mode is refused
// Columns:    Core/Wrecks/WrecksColumns.h and Core/Wrecks/WrecksReport.h (check and trace)
// Check:      the same calls beside the Lua; the shadow decides from the same inputs and reports what it would give the
//             engine. It writes nothing. It cannot compare feature ids (the engine gives them to Lua's wrecks)
// Lua:        Spring.KT1.Wrecks (WrecksBridge.h). The engine never calls Lua: Step hands Lua's part back
// Doc:        game-build docs/engine/rules/wrecks.md

#include <cstdlib>
#include <memory>
#include <string_view>

#include "Game/KT1/Core/Wrecks/WrecksConfig.h"
#include "Game/KT1/Core/Wrecks/WrecksSave.h"
#include "Game/KT1/Data/Config.h"
#include "Game/KT1/KT1Register.h"
#include "Game/KT1/KT1Registry.h"
#include "Lua/LuaParser.h"
#include "Lua/LuaUtils.h"
#include "System/Log/ILog.h"
#include "WrecksBridge.h"
#include "WrecksSystem.h"

namespace KT1 {
namespace {

namespace CW = Core::Wrecks;

class WrecksRule : public Rule {
public:
	// synced; off by default; honours the check-mode contract; saves its state in a saved game (LUA-FREE H06)
	WrecksRule() : Rule({Wrecks::NAME, 1, true, "eco_wrecks", false, true, false, Core::Registry::Persist::Saved}) {}

	Data::Report ReadConfig(std::string_view text, Data::Strictness strictness) override {
		return Data::ParseInto(text, strictness, config);
	}

	// gamedata/kt1/wrecks.lua: the data tables' values
	void LoadConfig(const LuaTable& t) override {
		config.rate_fix = t.GetBool("rate_fix", config.rate_fix);
		config.explosion_damage_scale = t.GetFloat("explosion_damage_scale", config.explosion_damage_scale);
		CW::Values v;
		const LuaTable e = t.SubTable("eco");
		v.eco = e.IsValid();
		v.massFactor = e.GetFloat("mass_factor", 0.0f);
		v.energyFactor = e.GetFloat("energy_factor", 0.0f);
		v.healthFactor = e.GetFloat("health_factor", 0.0f);
		v.overkillLimit = e.GetFloat("overkill_limit", 0.0f);
		v.minBuilt = e.GetFloat("min_fraction_built", 0.0f);
		v.delay = e.GetFloat("delay", 0.0f);
		if (e.KeyExists("water_factor")) v.waterFactor = e.GetFloat("water_factor", 0.0f);
		const LuaTable tiers = e.SubTable("tier_factor");
		for (int i = 1; i <= tiers.GetLength(); ++i) v.tierFactor.push_back(tiers.GetFloat(i, 0.0f));
		if (t.KeyExists("death_delay")) v.deathDelay = v.landDeathDelay = t.GetFloat("death_delay", 0.0f);
		if (t.KeyExists("ticks")) v.deathTicks = t.GetFloat("ticks", 0.0f);
		if (t.KeyExists("ship_s")) v.shipDelay = t.GetFloat("ship_s", 0.0f);
		values = std::move(v);
	}

	void Start() override {
		if (SwitchMode() == Rule::Mode::On) {
			const Rule* economy = Registry::Get().Find("Economy");
			if (economy == nullptr || economy->SwitchMode() != Rule::Mode::On) {
				LOG_L(L_FATAL, "[KT1] kt1_wrecks needs kt1_economy on (families/ECON.md section 3)");
				std::abort();
			}
		}
		system = std::make_unique<Wrecks::System>(config);
		system->SetValues(values);
	}

	void PushLua(lua_State* L) override { Wrecks::PushWrecksBridge(L); }

	// eco_wrecks.lua's place among the gadgets
	void LuaPasses(std::vector<LuaPass>& out) const override {
		out.push_back({"Wrecks", 10, {"GameFrame", "UnitDamaged", "UnitDestroyed", "FeaturePreDamaged", "FeatureDestroyed"}, {}, {}});   // DESIGN: the gadget layer
	}
	void RunPass(const std::string&, int frame) override { if (system) system->Step(frame); }
	bool PassGone(const std::string& name, const UnitGone& gone) override {
		if (system) system->UnitDestroyed(gone.unit, gone.def, gone.weapon);
		return true;
	}
	bool PassHit(const std::string&, const Blow& hit) override {
		if (system) system->UnitDamaged(hit.unit, hit.damage, hit.paralyzer);
		return true;
	}
	bool PassPropBlow(const std::string&, Blow& blow) override {
		if (!system) return true;
		blow.damage = system->FeatureDamaged(blow.unit, blow.damage, blow.weapon);
		blow.push = 1;
		return true;
	}
	int PassCallIn(const std::string&, const std::string& callin, lua_State* L, int first) override {
		if (!system) return 0;
		const int id = luaL_checkint(L, first);
		if (callin == "UnitDamaged") {          // unit, def, team, damage, paralyzer
			system->UnitDamaged(id, luaL_checkfloat(L, first + 3), lua_toboolean(L, first + 4) != 0);   // DESIGN: the call-in's arguments
		} else if (callin == "UnitDestroyed") { // unit, def, team, attacker, its def, its team, weapon def
			system->UnitDestroyed(id, luaL_checkint(L, first + 1), luaL_optint(L, first + 6, 0));   // DESIGN: the call-in's arguments
		} else if (callin == "FeatureDestroyed") {
			system->FeatureDestroyed(id);
		} else {                                // FeaturePreDamaged: feature, def, team, damage, weapon def
			const int weapon = lua_isnumber(L, first + 4) ? lua_toint(L, first + 4) : CW::NONE;   // DESIGN: the call-in's arguments
			lua_pushnumber(L, system->FeatureDamaged(id, luaL_checkfloat(L, first + 3), weapon));   // DESIGN: the call-in's arguments
			lua_pushnumber(L, 1);
			return 2;   // KT1 lint: allow number-label the values pushed
		}
		return 0;
	}

	uint32_t SaveVersion() const override { return Core::Wrecks::SAVE_VERSION; }
	void Save(Core::Registry::Writer& out) const override { if (system) system->Save(out); }
	bool Load(Core::Registry::Reader& in, uint32_t version) override {
		return system && version == Core::Wrecks::SAVE_VERSION && SwitchMode() == Rule::Mode::On && system->Load(in);
	}

	Wrecks::System* State() { return system.get(); }

private:
	KT1::Core::Wrecks::WrecksConfig config;
	KT1::Core::Wrecks::Values values;
	std::unique_ptr<Wrecks::System> system;
};

} // namespace

namespace Wrecks {

System* Running() {
	Rule* rule = Registry::Get().Find(NAME);
	if (rule == nullptr || rule->SwitchMode() == Rule::Mode::Off) return nullptr;
	return static_cast<WrecksRule*>(rule)->State();
}

System* Live() {
	System* system = Running();
	return (system != nullptr && !system->Checking()) ? system : nullptr;
}

} // namespace Wrecks

KT1_REGISTER_SYSTEM(Wrecks, 4630, WrecksRule)

} // namespace KT1
