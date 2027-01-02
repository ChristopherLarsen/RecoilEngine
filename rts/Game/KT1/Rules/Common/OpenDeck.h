/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1: a teleport pad: a structure with a raised platform whose every square is open to walking ("u" in its yardmap). It is ground to
// walk on: no body to collide with, and no obstacle round a unit that stands on it.
#pragma once

#include "Sim/Units/UnitDef.h"

#include <algorithm>

namespace KT1 {

inline bool IsOpenDeck(const UnitDef& def) {
	return !def.raisedPlatforms.empty() && !def.yardmap.empty()
		&& std::all_of(def.yardmap.begin(), def.yardmap.end(), [](YardMapStatus s) { return s == YARDMAP_UNBUILDABLE; });
}

} // namespace KT1
