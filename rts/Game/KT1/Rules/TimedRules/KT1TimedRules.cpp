/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 rule: TimedRules (version 1). Skeleton of the combat family (game-build tools/engine/kt1_scaffold.py):
// no logic yet. This file is the port's from here: the generator never rewrites it.
//
// Replaces:   cmb_stun; cmb_charge; cmb_crush
// Switch:     mod option kt1_timedrules = 0 / 1 / check; unset: the family's kt1_fam_combat
// Config:     data/kt1/timedrules.json (Core/TimedRules/TimedRule.h has the keys, defaults and labels)
// Phase:      after_move (spec)
// Columns:    Core/TimedRules/TimedRulesColumns.h (check, trace, replay)
// Check:      spec check_safe: no. RuleInfo.checkSafe stays false until the port computes the columns and reports
//             them (ReportTimedRulesColumns)
// Doc:        game-build docs/engine/rules/timedrules.md

#include "Game/KT1/KT1Register.h"
#include "Game/KT1/Data/Config.h"
#include "Game/KT1/Core/TimedRules/TimedRule.h"

namespace KT1 {
namespace {

class TimedRulesRule : public Rule {
public:
	TimedRulesRule() : Rule({"TimedRules", 1, true, "cmb_stun; cmb_charge; cmb_crush", false}) {}

	Data::Report ReadConfig(std::string_view text, Data::Strictness strictness) override {
		return Data::ParseInto(text, strictness, config);
	}

private:
	KT1::Core::TimedRules::TimedRulesConfig config;
};

} // namespace

KT1_REGISTER_SYSTEM(TimedRules, 4200, TimedRulesRule)

} // namespace KT1
