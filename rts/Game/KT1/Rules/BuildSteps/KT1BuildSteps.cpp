/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 rule: BuildSteps (version 1). Skeleton of the econ family (game-build tools/engine/kt1_scaffold.py):
// no logic yet. This file is the port's from here: the generator never rewrites it.
//
// Replaces:   game_eco
// Switch:     mod option kt1_buildsteps = 0 / 1 / check; unset: the family's kt1_fam_econ
// Config:     data/kt1/buildsteps.json (Core/BuildSteps/BuildStepsConfig.h has the keys, defaults and labels)
// Phase:      lua_step (spec)
// Columns:    Core/BuildSteps/BuildStepsColumns.h (check, trace, replay)
// Check:      spec check_safe: no. RuleInfo.checkSafe stays false until the port computes the columns and reports
//             them (ReportBuildStepsColumns)
// Doc:        game-build docs/engine/rules/buildsteps.md

#include "Game/KT1/KT1Register.h"
#include "Game/KT1/Data/Config.h"
#include "Game/KT1/Core/BuildSteps/BuildStepsConfig.h"

namespace KT1 {
namespace {

class BuildStepsRule : public Rule {
public:
	BuildStepsRule() : Rule({"BuildSteps", 1, true, "game_eco", false}) {}

	Data::Report ReadConfig(std::string_view text, Data::Strictness strictness) override {
		return Data::ParseInto(text, strictness, config);
	}

private:
	KT1::Core::BuildSteps::BuildStepsConfig config;
};

} // namespace

KT1_REGISTER_SYSTEM(BuildSteps, 4610, BuildStepsRule)

} // namespace KT1
