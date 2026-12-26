/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1: a shipyard builds beside its dock. The original holds the hull on the yard's build bone, to one side of the dock
// (UEB0103, UAB0103, URB0103, XSB0103 and their higher tiers: Display.BuildAttachBone; FactoryUnit.lua:441-448). Ours
// gives the bone's place in the factory def: customParams eco_berth_x to the side and eco_berth_z ahead, elmos.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace KT1::Core::Placement {

inline constexpr float BERTH_GAP = 2.0f;   // DESIGN: elmos of open water between a hull and the dock

// How far to the side the hull's centre lies. DESIGN: our docks and hulls are not the original's, so a hull that would
// reach into the dock lies as much farther out as its half beam needs.
inline float BerthSide(float berth, float dockEdge, float halfBeam) {
	if (berth == 0.0f) return 0.0f;
	const float out = std::max(std::fabs(berth), dockEdge + halfBeam + BERTH_GAP);
	return berth < 0.0f ? -out : out;
}

// The yard's side and ahead as map axes, by build facing (0 south, 1 east, 2 north, 3 west), as the exit points turn
// (Core/Rally SidePoint). A site's own centre turns the same way: the original's skirt starts at Physics.SkirtOffset from the
// footprint's low corner (RUnitBlueprint.cpp GetSkirtRect), so a yard's dock stands to one side of its site and the berth is
// inside it. Ours gives the way between the two centres: customParams place_shift_x and place_shift_z, elmos.
struct BerthOffset { float x = 0.0f, z = 0.0f; };
inline BerthOffset TurnBerth(float side, float ahead, int32_t facing) {
	const float fx = float((facing == 1) - (facing == 3));
	const float fz = float((facing == 0) - (facing == 2));
	return {fz * side + fx * ahead, fz * ahead - fx * side};
}

} // namespace KT1::Core::Placement
