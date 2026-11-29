/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 rule: Placement (version 1). Skeleton of the econ family (game-build tools/engine/kt1_scaffold.py):
// no logic yet. This file is the port's from here: the generator never rewrites it.
//
// Replaces:   game_placement; map_props
// Switch:     mod option kt1_placement = 0 / 1 / check; unset: the family's kt1_fam_econ
// Config:     data/kt1/placement.json (Core/Placement/PlacementConfig.h has the keys, defaults and labels)
// Phase:      allow_chain (spec)
// Columns:    Core/Placement/PlacementColumns.h (check, trace, replay)
// Check:      spec check_safe: no. RuleInfo.checkSafe stays false until the port computes the columns and reports
//             them (ReportPlacementColumns)
// Doc:        game-build docs/engine/rules/placement.md

#include "Game/KT1/KT1Register.h"
#include "Game/KT1/Data/Config.h"
#include "Game/KT1/Core/Placement/PlacementConfig.h"

namespace KT1 {
namespace {

class PlacementRule : public Rule {
public:
	PlacementRule() : Rule({"Placement", 1, true, "game_placement; map_props", false}) {}

	Data::Report ReadConfig(std::string_view text, Data::Strictness strictness) override {
		return Data::ParseInto(text, strictness, config);
	}

private:
	KT1::Core::Placement::PlacementConfig config;
};

} // namespace

KT1_REGISTER_SYSTEM(Placement, 2400, PlacementRule)

} // namespace KT1
