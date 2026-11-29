/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Economy core: what a settle computed, column by column (EconomyColumns.h), under the keys game_eco.lua's stub
// answers. One definition for the engine's check and the replay: army columns are keyed by team id, the upkeep columns by
// unit id, the grants (handle, share, in order) under id 0, a field range by (unit, 0 radar / 1 sonar). No engine include.

#ifndef KT1_CORE_ECONOMY_REPORT_H
#define KT1_CORE_ECONOMY_REPORT_H

#include <array>
#include <vector>

#include "Game/KT1/Core/Economy/EconomyStep.h"

namespace KT1::Core::Economy {

// row(id): the functor that takes (column, value, compare) for that key. range(unit, sonar, value). hud: the HUD's
// figures are due this step.
template<class Row, class Range> void Report(const EconomyStep& step, const World& world, bool hud, Row&& row, Range&& range) {
	for (int32_t team = 0; team < step.Teams(); ++team) {
		const Army& a = step.ArmyOf(team);
		if (!a.active) continue;
		const auto give = row(team);
		give("income_m", a.income.m, true);
		give("income_e", a.income.e, true);
		give("request_m", a.request.m, true);
		give("request_e", a.request.e, true);
		give("share_m", a.share[MASS], true);
		give("share_e", a.share[ENERGY], true);
		give("drawn_m", a.drawn.m, true);
		give("drawn_e", a.drawn.e, true);
		const Amounts store = step.Store(team);
		give("stored_m", store.m, true);
		give("stored_e", store.e, true);
		give("overflow_given", std::array<float, RESOURCES>{a.given.m, a.given.e}, true);
		give("power_frac", step.FieldFraction(team), true);
		give("power_rfrac", step.PowerFraction(team), true);
		give("field_scale", step.PowerScale(team), true);
		if (!hud) continue;
		const Spend s = step.SpendOf(team);
		give("rules_written", std::array<float, 6>{step.Income(team, MASS, world), step.Income(team, ENERGY, world),   // KT1 lint: allow number-label the six HUD figures
			s.requested.m, s.requested.e, s.granted.m, s.granted.e}, true);
	}
	std::vector<float> grants;
	grants.reserve(step.Granted().size() * 2);
	for (const Grant& g : step.Granted()) {
		grants.push_back(static_cast<float>(g.tag));
		grants.push_back(g.share);
	}
	row(0)("grants", grants, true);
	for (const UnitId unit : step.Units().Upkeeps()) {
		const Upkeep& k = step.Units().At(unit).upkeep;
		const auto give = row(unit);
		give("upkeep_on", k.on, true);
		give("upkeep_share", k.hasShare ? k.share : 0.0f, true);
		give("restart_step", static_cast<int32_t>(k.restartAt), true);
	}
	for (const FieldWrite& w : step.FieldWrites()) range(w.unit, w.sonar ? 1 : 0, w.range);
}

} // namespace KT1::Core::Economy

#endif
