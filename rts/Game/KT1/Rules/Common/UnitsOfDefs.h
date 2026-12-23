/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Rules: the units of a few defs, from the unit handler's lists per team and def. A rule that works on a handful of defs need not
// walk every active unit each step (P17, idle cost). The order is by team, then def: sort the ids where the order counts.

#ifndef KT1_RULES_COMMON_UNITS_OF_DEFS_H
#define KT1_RULES_COMMON_UNITS_OF_DEFS_H

#include <vector>

#include "Sim/Misc/TeamHandler.h"
#include "Sim/Units/UnitHandler.h"

namespace KT1 {

// f(const CUnit*) must not create, remove or give a unit
template<class F> void ForUnitsOfDefs(const std::vector<int>& defs, const F& f) {
	if (defs.empty()) return;
	for (int team = 0, n = teamHandler.ActiveTeams(); team < n; ++team)
		for (const int def : defs)
			for (const CUnit* u : unitHandler.GetUnitsByTeamAndDef(team, def)) f(u);
}

} // namespace KT1

#endif
