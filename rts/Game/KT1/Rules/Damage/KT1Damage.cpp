/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 rule: Damage (version 1). Skeleton of the combat family (game-build tools/engine/kt1_scaffold.py):
// no logic yet. This file is the port's from here: the generator never rewrites it.
//
// Replaces:   cmb_damage; cmb_impact_patterns; death_blast
// Switch:     mod option kt1_damage = 0 / 1 / check; unset: the family's kt1_fam_combat
// Config:     data/kt1/damage.json (Core/Damage/DamageConfig.h has the keys, defaults and labels)
// Phase:      pre_damaged_chain (spec)
// Columns:    Core/Damage/DamageColumns.h (check, trace, replay)
// Check:      spec check_safe: no. RuleInfo.checkSafe stays false until the port computes the columns and reports
//             them (ReportDamageColumns)
// Doc:        game-build docs/engine/rules/damage.md

#include "Game/KT1/KT1Register.h"
#include "Game/KT1/Data/Config.h"
#include "Game/KT1/Core/Damage/DamageConfig.h"

namespace KT1 {
namespace {

class DamageRule : public Rule {
public:
	DamageRule() : Rule({"Damage", 1, true, "cmb_damage; cmb_impact_patterns; death_blast", false}) {}

	Data::Report ReadConfig(std::string_view text, Data::Strictness strictness) override {
		return Data::ParseInto(text, strictness, config);
	}

private:
	KT1::Core::Damage::DamageConfig config;
};

} // namespace

KT1_REGISTER_SYSTEM(Damage, 4100, DamageRule)

} // namespace KT1
