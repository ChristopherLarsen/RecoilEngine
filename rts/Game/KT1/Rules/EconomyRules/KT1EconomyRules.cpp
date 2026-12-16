/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 rule: EconomyRules (version 1). The economy's small rules, ported as the Lua has them: tech progression
// (REQ ECO-013), adjacency bonuses (REQ ECO-014), build item availability reasons, the deferred unit rules (scout
// deploy, air launch, dock float-out), structure upgrades and enhancements (REQ ECO-011), and cancel and decay
// (REQ ECO-016, BLD-REFUND).
//
// Replaces:   eco_tech; eco_adjacency; bld_reasons; unit_t36_rules; eco_upgrade; eco_cancel (each gadget stays as the
//             stub that forwards its call-ins and hands in what only Lua knows: the restrictions table, the unit cap,
//             fixed-time armies, the values of its data files, paused builders, build rates, the upgrades' requests and
//             the replacement of an upgraded structure)
// Switch:     mod option kt1_economyrules = 0 / 1 / check; unset: the family's kt1_fam_econ. On needs kt1_economy on
//             (families/ECON.md section 3)
// Config:     data/kt1/economyrules.json (Core/EconomyRules/EconomyRulesConfig.h has the keys, defaults and labels).
//             Not read by this version: every value is the Lua's, handed in
// Phase:      none of its own: Spring.KT1.EconomyRules.*, at each gadget's place in the gadget chain
// State:      Core/EconomyRules/T36.h, Tech.h, Adjacency.h, Reasons.h, Upgrade.h, Cancel.h
// Saved game: Persist::Saved (LUA-FREE H06), Core/EconomyRules/EconomyRulesSave.h: each part's state and the settings the
//             gadgets handed in at their Initialize (a load runs none of it). Rebuilt, not saved: what the unit defs say, the
//             build options, Reasons' last looks (they hold a Lua table's identity: each builder is redone once). A load in
//             check mode is refused
// Columns:    Core/EconomyRules/EconomyRulesColumns.h and Core/EconomyRules/Report.h (check and trace)
// Check:      the same calls beside the Lua; the shadow decides from the same inputs and reports what it would give the
//             engine. It writes nothing
// Lua:        Spring.KT1.EconomyRules (EconomyRulesBridge.h)
// Doc:        game-build docs/engine/rules/economyrules.md

#include <cstdlib>
#include <memory>
#include <string_view>

#include "EconomyRulesBridge.h"
#include "EconomyRulesSystem.h"
#include "Game/KT1/Core/EconomyRules/EconomyRulesConfig.h"
#include "Game/KT1/Core/EconomyRules/EconomyRulesSave.h"
#include "Game/KT1/Data/Config.h"
#include "Game/KT1/KT1Register.h"
#include "Game/KT1/KT1Registry.h"
#include "System/Log/ILog.h"

namespace KT1 {
namespace {

class EconomyRulesRule : public Rule {
public:
	// synced; off by default; honours the check-mode contract; saves its state in a saved game (LUA-FREE H06)
	EconomyRulesRule() : Rule({EconomyRules::NAME, 1, true,
		"eco_tech; eco_adjacency; bld_reasons; unit_t36_rules; eco_upgrade; eco_cancel", false, true, false,
		Core::Registry::Persist::Saved}) {}

	Data::Report ReadConfig(std::string_view text, Data::Strictness strictness) override {
		return Data::ParseInto(text, strictness, config);
	}

	void Start() override {
		if (SwitchMode() == Rule::Mode::On) {
			const Rule* economy = Registry::Get().Find("Economy");
			if (economy == nullptr || economy->SwitchMode() != Rule::Mode::On) {
				LOG_L(L_FATAL, "[KT1] kt1_economyrules needs kt1_economy on (families/ECON.md section 3)");
				std::abort();
			}
		}
		system = std::make_unique<EconomyRules::System>();
		system->defsConfig = &config;
	}

	void PushLua(lua_State* L) override { EconomyRules::PushEconomyRulesBridge(L); }

	uint32_t MinLoadVersion() const override { return 1; }
	uint32_t SaveVersion() const override { return Core::EconomyRules::SAVE_VERSION; }
	void Save(Core::Registry::Writer& out) const override { if (system) system->Save(out); }
	bool Load(Core::Registry::Reader& in, uint32_t version) override {
		return system && version >= MinLoadVersion() && version <= SaveVersion()
			&& SwitchMode() == Rule::Mode::On && system->Load(in, version);
	}

	EconomyRules::System* State() { return system.get(); }

private:
	KT1::Core::EconomyRules::EconomyRulesConfig config;
	std::unique_ptr<EconomyRules::System> system;
};

} // namespace

namespace EconomyRules {

System* Running() {
	Rule* rule = Registry::Get().Find(NAME);
	if (rule == nullptr || rule->SwitchMode() == Rule::Mode::Off) return nullptr;
	return static_cast<EconomyRulesRule*>(rule)->State();
}

} // namespace EconomyRules

KT1_REGISTER_SYSTEM(EconomyRules, 4640, EconomyRulesRule)

} // namespace KT1
