/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 rule: EconomyRules (version 1). Skeleton of the econ family (game-build tools/engine/kt1_scaffold.py):
// no logic yet. This file is the port's from here: the generator never rewrites it.
//
// Replaces:   eco_upgrade; eco_cancel; eco_adjacency; eco_tech; bld_reasons; unit_t36_rules
// Switch:     mod option kt1_economyrules = 0 / 1 / check; unset: the family's kt1_fam_econ
// Config:     data/kt1/economyrules.json (Core/EconomyRules/EconomyRulesConfig.h has the keys, defaults and
//             labels)
// Phase:      events (spec)
// Columns:    Core/EconomyRules/EconomyRulesColumns.h (check, trace, replay)
// Check:      spec check_safe: no. RuleInfo.checkSafe stays false until the port computes the columns and reports
//             them (ReportEconomyRulesColumns)
// Doc:        game-build docs/engine/rules/economyrules.md

#include "Game/KT1/KT1Register.h"
#include "Game/KT1/Data/Config.h"
#include "Game/KT1/Core/EconomyRules/EconomyRulesConfig.h"

namespace KT1 {
namespace {

class EconomyRulesRule : public Rule {
public:
	EconomyRulesRule() : Rule({"EconomyRules", 1, true, "eco_upgrade; eco_cancel; eco_adjacency; eco_tech; bld_reasons; unit_t36_rules", false}) {}

	Data::Report ReadConfig(std::string_view text, Data::Strictness strictness) override {
		return Data::ParseInto(text, strictness, config);
	}

private:
	KT1::Core::EconomyRules::EconomyRulesConfig config;
};

} // namespace

KT1_REGISTER_SYSTEM(EconomyRules, 4640, EconomyRulesRule)

} // namespace KT1
