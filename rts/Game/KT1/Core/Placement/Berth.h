/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1: a shipyard builds beside its dock. The original holds the hull on the yard's build bone, to one side of the dock
// (UEB0103, UAB0103, URB0103, XSB0103 and their higher tiers: Display.BuildAttachBone; FactoryUnit.lua:441-448). Ours
// gives the bone's place in the factory def: customParams eco_berth_x to the side and eco_berth_z ahead, elmos.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <optional>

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

// A Gantry builds on an open pad in front of its tower. A hull whose stern would reach into the tower stands as much farther ahead as it
// needs, its centre still over the pad. An aircraft too long for that is built above the tower. All in elmos, from the Gantry's centre:
// the tower's front (negative: behind the centre), its top, the hull's reach behind its own centre, the room ahead.
struct PadPlace { float ahead = 0.0f, lift = 0.0f; };
inline PadPlace ClearOfTower(float front, float top, float reach, float room, bool flies) {
	const float need = std::max(0.0f, front + BERTH_GAP + reach);
	if (need > room && flies) return {0.0f, top + BERTH_GAP};
	return {std::min(need, room), 0.0f};
}

// The way out for a hull still beside the dock: straight on along its own berth, the way it faces, until it is `past` elmos ahead of
// or behind the yard's centre; the original moves it to such a point before any other order (SeaFactoryUnit.lua CalculateRollOffPoint).
// All on the map's axes from the yard's centre: the hull (x, z), its front (dx, dz), its goal. No value: the goal lies on that way.
inline std::optional<BerthOffset> BerthWay(BerthOffset hull, BerthOffset front, BerthOffset goal, int32_t facing, float past) {
	const BerthOffset fwd = TurnBerth(0, 1, facing), side = TurnBerth(1, 0, facing);
	const auto dot = [](BerthOffset a, BerthOffset b) { return a.x * b.x + a.z * b.z; };
	const float way = dot(front, fwd) < 0.0f ? -1.0f : 1.0f, lateral = dot(hull, side);
	if (dot(goal, fwd) * way >= past && std::fabs(dot(goal, side) - lateral) <= 4.0f) return std::nullopt;   // DESIGN: half a square
	return TurnBerth(lateral, past * way, facing);
}

} // namespace KT1::Core::Placement
