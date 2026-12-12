/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
#include "Game/KT1/Core/Hiding/StationaryHide.h"

namespace KT1::Core::Hiding {

bool StationaryHide::Step(const HideConfig& cfg, const HideInput& in) {
	if (!in.built || !in.allowed || in.moving || in.fired) {
		hidden = false;
		// firing or moving restarts the wait; an unbuilt unit or a switched-off one holds it at zero
		waited = 0;
		return hidden;
	}
	if (hidden)
		return true;
	if (++waited >= cfg.waitSteps) hidden = true;
	return hidden;
}

} // namespace KT1::Core::Hiding
