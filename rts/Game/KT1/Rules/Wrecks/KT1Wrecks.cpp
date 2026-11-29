/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 rule: Wrecks (version 1). Skeleton of the econ family (game-build tools/engine/kt1_scaffold.py):
// no logic yet. This file is the port's from here: the generator never rewrites it.
//
// Replaces:   eco_wrecks
// Switch:     mod option kt1_wrecks = 0 / 1 / check; unset: the family's kt1_fam_econ
// Config:     data/kt1/wrecks.json (Core/Wrecks/WrecksConfig.h has the keys, defaults and labels)
// Phase:      events (spec)
// Columns:    Core/Wrecks/WrecksColumns.h (check, trace, replay)
// Check:      spec check_safe: no. RuleInfo.checkSafe stays false until the port computes the columns and reports
//             them (ReportWrecksColumns)
// Doc:        game-build docs/engine/rules/wrecks.md

#include "Game/KT1/KT1Register.h"
#include "Game/KT1/Data/Config.h"
#include "Game/KT1/Core/Wrecks/WrecksConfig.h"

namespace KT1 {
namespace {

class WrecksRule : public Rule {
public:
	WrecksRule() : Rule({"Wrecks", 1, true, "eco_wrecks", false}) {}

	Data::Report ReadConfig(std::string_view text, Data::Strictness strictness) override {
		return Data::ParseInto(text, strictness, config);
	}

private:
	KT1::Core::Wrecks::WrecksConfig config;
};

} // namespace

KT1_REGISTER_SYSTEM(Wrecks, 4630, WrecksRule)

} // namespace KT1
