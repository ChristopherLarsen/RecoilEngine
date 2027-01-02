/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
#ifndef KT1_UI_HUD_SELECT_SAME_IN_VIEW_H
#define KT1_UI_HUD_SELECT_SAME_IN_VIEW_H

#include "Game/KT1/Core/HudSelect/Select.h"
#include "Game/KT1/Host/HudUnitReads.h"

namespace KT1::HudUnits {

// A double click expands the first click across the view, structures that
// are upgrading included (PARITY:faf-re CWldSession.cpp:10830-10840 leaves out
// only the unfinished new half, a unit ours does not have). A blinking or
// unfinished unit may lack an icon rectangle and still be in the camera frustum.
inline std::vector<int> SameInView(lua_State* L, int team, int clicked) {
	std::vector<int> result;
	const auto* def = Of(L, clicked);
	if (def == nullptr || TeamOf(clicked) != team) return result;
	result.push_back(clicked);
	for (const int id: OfTeam(team)) {
		if (id == clicked || Of(L, id) != def) continue;
		if (Core::HudSelect::KindInView({true, Selectable(id), Drawn(id), Transporter(id).has_value()})) result.push_back(id);
	}
	return result;
}

} // namespace KT1::HudUnits

#endif
