/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 (OR11, ui-scan gap): the unit the pick square hovers at a window point from the top left, in the local player's
// sight, for the engine's own order targeting (Game/UI/GuiHandler.cpp KT1 hooks). None: the square is off or holds no unit,
// and the caller keeps its ray.

#ifndef KT1_HOST_PICK_TARGET_H
#define KT1_HOST_PICK_TARGET_H

#include <optional>

namespace KT1::HudUnits {
std::optional<int> PickedAt(int x, int y);
}

#endif
