/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 rule: Veterancy (version 1). Skeleton of the combat family (game-build tools/engine/kt1_scaffold.py):
// no logic yet. This file is the port's from here: the generator never rewrites it.
//
// Replaces:   unit_veterancy
// Switch:     mod option kt1_veterancy = 0 / 1 / check; unset: the family's kt1_fam_combat
// Config:     data/kt1/veterancy.json (Core/Veterancy/VetConfig.h has the keys, defaults and labels)
// Phase:      events (spec)
// Columns:    Core/Veterancy/VeterancyColumns.h (check, trace, replay)
// Check:      spec check_safe: no. RuleInfo.checkSafe stays false until the port computes the columns and reports
//             them (ReportVeterancyColumns)
// Doc:        game-build docs/engine/rules/veterancy.md

#include "Game/KT1/KT1Register.h"
#include "Game/KT1/Data/Config.h"
#include "Game/KT1/Core/Veterancy/VetConfig.h"

namespace KT1 {
namespace {

class VeterancyRule : public Rule {
public:
	VeterancyRule() : Rule({"Veterancy", 1, true, "unit_veterancy", false}) {}

	Data::Report ReadConfig(std::string_view text, Data::Strictness strictness) override {
		return Data::ParseInto(text, strictness, config);
	}

private:
	KT1::Core::Veterancy::VetConfig config;
};

} // namespace

KT1_REGISTER_SYSTEM(Veterancy, 4300, VeterancyRule)

} // namespace KT1
