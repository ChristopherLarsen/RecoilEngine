/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
#ifndef KT1_UI_HUD_SELECT_SAME_IN_VIEW_H
#define KT1_UI_HUD_SELECT_SAME_IN_VIEW_H

#include "Game/KT1/Host/HudUnitReads.h"

namespace KT1::HudUnits {

// A double click expands the first click across the view. A structure
// upgrading to another blueprint stays selectable directly, but is not
// picked up from a neighbour. A blinking or unfinished unit may lack an
// icon rectangle and still be in the camera frustum.
inline std::vector<int> SameInView(lua_State* L, int team, int clicked) {
	std::vector<int> result;
	const auto* def = Of(L, clicked);
	if (def == nullptr || TeamOf(clicked) != team) return result;
	result.push_back(clicked);
	constexpr float UPGRADING = 2.0f;   // eco_upgrade_state: running
	for (const int id: OfTeam(team)) {
		if (id == clicked || Of(L, id) != def || !Valid(id) || !Drawn(id) || Transporter(id)) continue;
		if (Rule(id, "eco_upgrade_state") != UPGRADING) result.push_back(id);
	}
	return result;
}

} // namespace KT1::HudUnits

#endif
