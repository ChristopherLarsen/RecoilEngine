/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Economy, check mode: what the shadow settle would write and grant, under the keys game_eco.lua's stub answers
// (Core/Economy/EconomyColumns.h names the columns; Host/CheckColumns.h the keys). Army columns are keyed by team id, the
// upkeep and field columns by unit id, the grants (handle, share, in order) under id 0.

#include "EconomySystem.h"

#include <array>
#include <vector>

#include "Game/KT1/Host/CheckColumns.h"
#include "Sim/Misc/GlobalSynced.h"

namespace KT1::Economy {

namespace CE = Core::Economy;

void System::Report() {
	for (int32_t team = 0; team < step.Teams(); ++team) {
		const CE::Army& a = step.ArmyOf(team);
		if (!a.active) continue;
		const CheckColumns give{NAME, team};
		give("income_m", a.income.m, true);
		give("income_e", a.income.e, true);
		give("request_m", a.request.m, true);
		give("request_e", a.request.e, true);
		give("share_m", a.share[CE::MASS], true);
		give("share_e", a.share[CE::ENERGY], true);
		give("drawn_m", a.drawn.m, true);
		give("drawn_e", a.drawn.e, true);
		const CE::Amounts store = step.Store(team);
		give("stored_m", store.m, true);
		give("stored_e", store.e, true);
		give("overflow_given", std::array<float, CE::RESOURCES>{a.given.m, a.given.e}, true);
		give("power_frac", step.FieldFraction(team), true);
		give("power_rfrac", step.PowerFraction(team), true);
		give("field_scale", step.PowerScale(team), true);
		if (gs->frameNum % stepsPerHud != 0) continue;
		const CE::Spend s = step.SpendOf(team);
		give("rules_written", std::array<float, 6>{step.Income(team, CE::MASS, world), step.Income(team, CE::ENERGY, world),   // KT1 lint: allow number-label the six HUD figures
			s.requested.m, s.requested.e, s.granted.m, s.granted.e}, true);
	}
	static std::vector<float> grants;
	grants.clear();
	for (const CE::Grant& g : step.Granted()) {
		grants.push_back(static_cast<float>(g.tag));
		grants.push_back(g.share);
	}
	CheckColumns{NAME, 0}("grants", grants, true);
	ReportUnits();
}

void System::ReportUnits() {
	for (const CE::UnitId unit : step.Units().Upkeeps()) {
		const CE::Upkeep& k = step.Units().At(unit).upkeep;
		const CheckColumns give{NAME, unit};
		give("upkeep_on", k.on, true);
		give("upkeep_share", k.hasShare ? k.share : 0.0f, true);
		give("restart_step", static_cast<int32_t>(k.restartAt), true);
	}
	for (const CE::FieldWrite& w : step.FieldWrites()) Check::Native(NAME, "field_range", w.unit, w.sonar ? 1 : 0, 0, w.range);
}

} // namespace KT1::Economy
