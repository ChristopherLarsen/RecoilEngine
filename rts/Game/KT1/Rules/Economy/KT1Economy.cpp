/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 rule: Economy (version 1). Skeleton of the econ family (game-build tools/engine/kt1_scaffold.py):
// no logic yet. This file is the port's from here: the generator never rewrites it.
//
// Replaces:   game_eco
// Switch:     mod option kt1_economy = 0 / 1 / check; unset: the family's kt1_fam_econ
// Config:     data/kt1/economy.json (Core/Economy/EconomyConfig.h has the keys, defaults and labels)
// Phase:      lua_step (spec)
// Columns:    Core/Economy/EconomyColumns.h (check, trace, replay)
// Check:      spec check_safe: yes. RuleInfo.checkSafe stays false until the port computes the columns and reports
//             them (ReportEconomyColumns)
// Doc:        game-build docs/engine/rules/economy.md

#include "Game/KT1/KT1Register.h"
#include "Game/KT1/Data/Config.h"
#include "Game/KT1/Core/Economy/EconomyConfig.h"

namespace KT1 {
namespace {

class EconomyRule : public Rule {
public:
	EconomyRule() : Rule({"Economy", 1, true, "game_eco", false}) {}

	Data::Report ReadConfig(std::string_view text, Data::Strictness strictness) override {
		return Data::ParseInto(text, strictness, config);
	}

private:
	KT1::Core::Economy::EconomyConfig config;
};

} // namespace

KT1_REGISTER_SYSTEM(Economy, 4620, EconomyRule)

} // namespace KT1
