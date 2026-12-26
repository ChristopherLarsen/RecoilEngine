/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 draw system OrderLines: a factory's drawn order list. The rally rule keeps a factory's rally (Move A, Patrol B, C) and
// the engine refuses those orders, so newUnitCommands stays empty and no echo confirms a click. The published rally (rules
// params rally_n, rally_<i>_cmd, _t, _x, _y, _z) is the factory's confirmed list for its lines and its Shift preview.

#ifndef KT1_DRAW_ORDERLINES_FACTORY_RALLY_H
#define KT1_DRAW_ORDERLINES_FACTORY_RALLY_H

#include <string>
#include <vector>

#include "Game/KT1/Host/DrawView.h"

namespace KT1 {
namespace Draw {

// Appends any unit's published rally (a factory's, a mobile factory's) to out, at most max orders (-1: all); true when it has one
inline bool RallyCommands(const DrawView& view, int unit, int max, std::vector<CommandView>& out) {
	float n = 0.0f;
	if (!view.UnitRulesParam(unit, "rally_n", n) || n < 1.0f) return false;
	const size_t had = out.size();
	for (int i = 1; i <= static_cast<int>(n); ++i) {
		if (max >= 0 && static_cast<int>(out.size()) >= max) break;
		const std::string p = "rally_" + std::to_string(i) + "_";
		float cmd = 0.0f, t = 0.0f;
		if (!view.UnitRulesParam(unit, p + "cmd", cmd) || cmd == 0.0f) continue;
		if (!view.UnitRulesParam(unit, p + "t", t)) t = 0.0f;
		CommandView c;
		c.id = static_cast<int>(cmd);
		if (t != 0.0f) { c.nParams = 1; c.params[0] = t; }
		else {
			c.nParams = 3;
			view.UnitRulesParam(unit, p + "x", c.params[0]);
			view.UnitRulesParam(unit, p + "y", c.params[1]);
			view.UnitRulesParam(unit, p + "z", c.params[2]);
		}
		out.push_back(c);
	}
	return out.size() > had;
}

// A mobile factory's list is its own orders, even when it has none; the rally ribbon (RibbonPreviewDraw.cpp) draws its rally.
// Appends the factory's published rally to an empty list; true when the list is the rally (pending clicks then settle on it)
inline bool FactoryRallyCommands(const DrawView& view, int unit, int max, std::vector<CommandView>& out) {
	float n = 0.0f;
	if (!out.empty() || !view.UnitRulesParam(unit, "rally_n", n) || n < 1.0f) return false;
	UnitStatus status;
	UnitDefView def;
	if (!view.Status(unit, status) || !view.UnitDefInfo(status.defId, def) || !def.isFactory) return false;
	return RallyCommands(view, unit, max, out);
}

} // namespace Draw
} // namespace KT1

#endif
