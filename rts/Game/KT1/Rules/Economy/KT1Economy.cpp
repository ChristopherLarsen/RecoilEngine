/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 rule: Economy (version 1). The settle of the construction economy: production and upkeep, the requests of every
// consumer, the shares, the army stores, the power fraction and field ranges (REQ ECO-001 to ECO-003, ECO-014, MCH-004 R4).
//
// Replaces:   the settlement of LuaRules/Gadgets/game_eco.lua (build, repair, reclaim and capture stay until BuildSteps);
//             the gadget stays as the stub that forwards its unit call-ins and drives Step
// Switch:     mod option kt1_economy = 0 / 1 / check; unset: the family's kt1_fam_econ
// Config:     data/kt1/economy.json (Core/Economy/EconomyConfig.h has the keys, defaults and labels)
// Phase:      none of its own: Spring.KT1.Economy.Step(), at game_eco's place in the frame (families/ECON.md section 3)
// State:      per unit and army (Core/Economy/Ledger.h, EconomyStep.h)
// Check:      the same calls beside the Lua economy; the shadow settles the same inputs and reports what it would write
//             and grant (Core/Economy/EconomyColumns.h names the columns). It writes nothing
// Lua:        Spring.KT1.Economy (EconomyBridge.h). The engine never calls Lua: Step hands Lua's grants back
// Doc:        game-build docs/engine/rules/economy.md

#include <memory>
#include <string_view>

#include "EconomyBridge.h"
#include "EconomySystem.h"
#include "Game/KT1/Core/Economy/EconomySave.h"
#include "Game/KT1/Data/Config.h"
#include "Game/KT1/KT1Register.h"
#include "Game/KT1/KT1Registry.h"
#include "System/Log/ILog.h"

namespace KT1 {
namespace Economy { bool NaturalProducerOnLoad(int32_t id); }   // EconomySystem.cpp, v2 save migration
namespace {

class EconomyRule : public Rule {
public:
	// not synced state of its own to others; on by default (no), honours the check-mode contract (yes); shows no fakes;
	// saves its state in a saved game (LUA-FREE H06)
	EconomyRule() : Rule({Economy::NAME, 1, true, "game_eco (settlement)", false, true, false, Core::Registry::Persist::Saved}) {}

	Data::Report ReadConfig(std::string_view text, Data::Strictness strictness) override {
		return Data::ParseInto(text, strictness, config);
	}

	void Start() override {
		system = std::make_unique<Economy::System>(config);
		system->Start();
		LOG("[KT1] Economy: settles every %d steps", static_cast<int>(system->Core().Values().stepsPerSettle));
	}

	void PushLua(lua_State* L) override { Economy::PushEconomyBridge(L); }

	uint32_t MinLoadVersion() const override { return Core::Economy::MIN_SAVE_VERSION; }
	uint32_t SaveVersion() const override { return Core::Economy::SAVE_VERSION; }
	void Save(Core::Registry::Writer& out) const override { if (system) system->Save(out); }
	bool Load(Core::Registry::Reader& in, uint32_t version) override {
		if (!system || version < MinLoadVersion() || version > SaveVersion() || !system->Load(in)) return false;
		Core::Economy::SaveAccess::RestoreProducerFlags(system->Core(), version, Economy::NaturalProducerOnLoad);
		return true;
	}

	Economy::System* State() { return system.get(); }

private:
	Core::Economy::EconomyConfig config;
	std::unique_ptr<Economy::System> system;
};

} // namespace

namespace Economy {

System* Running() {
	static constinit Registry::Kept kept{NAME};
	Rule* rule = kept.Get();
	if (rule == nullptr || rule->SwitchMode() == Rule::Mode::Off) return nullptr;
	return static_cast<EconomyRule*>(rule)->State();
}

System* Live() {
	System* system = Running();
	return (system != nullptr && !system->Checking()) ? system : nullptr;
}

} // namespace Economy

KT1_REGISTER_SYSTEM(Economy, 4620, EconomyRule)

} // namespace KT1
