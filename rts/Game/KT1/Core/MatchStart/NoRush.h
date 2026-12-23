/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Core: the no-rush circle of an army (DS-000263, DS-000268): where it lies on a map and what it holds. Orders, patrol
// work, the drawn ring and every automatic choice of a target use this one rule. No engine include.

#ifndef KT1_CORE_MATCHSTART_NORUSH_H
#define KT1_CORE_MATCHSTART_NORUSH_H

#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

#include "Game/KT1/Core/TerrainTypes/TerrainTypes.h"

namespace KT1::Core::MatchStart {

constexpr float NO_RUSH_ELMOS = 8;   // elmos in a map unit; the map list gives the circles in map units

struct NoRush {
	float x = 0, z = 0, radius = 0;   // radius 0: no circle (the option is off, or its time is over)
	// PARITY:faf-re Unit::UpdateBlipsInRange passes over only what lies farther than the radius: the edge is inside
	bool Contains(float px, float pz) const {
		const float dx = px - x, dz = pz - z;
		return radius <= 0 || dx * dx + dz * dz <= radius * radius;
	}
};

struct NoRushMap {   // one map's entry in the map list, map units
	struct Offset { float x = 0, z = 0; };
	std::optional<float> radius;   // none: the game's default
	std::vector<Offset> offsets;   // by start point, from the first
};

// elmos
inline float NoRushRadius(const NoRushMap& map, float defaultUnits) {
	const float units = map.radius.value_or(0);
	// PARITY: a missing or invalid map entry must not disable an active protection timer.
	return (units > 0 ? units : (defaultUnits > 0 ? defaultUnits : 100.0f)) * NO_RUSH_ELMOS;
}

// the circle of an army that starts at (startX, startZ) on the map's start point `point` (from 1; 0: none), radius in elmos
inline NoRush NoRushAt(const NoRushMap& map, float startX, float startZ, int32_t point, float radius) {
	NoRush c{startX, startZ, radius};
	if (point > 0 && static_cast<size_t>(point) <= map.offsets.size()) {
		c.x += map.offsets[point - 1].x * NO_RUSH_ELMOS;
		c.z += map.offsets[point - 1].z * NO_RUSH_ELMOS;
	}
	return c;
}

// PARITY:MR6 (faf-re Sim.cpp:2877-2886, 2963-2975): the circle holds every order with a target, ours too. What the target of
// one of our own orders is: a point (its first three parameters), a unit (its first), or none (a switch, a stop).
enum class OwnTarget : uint8_t { None, Point, Unit };
constexpr OwnTarget TargetOfOwn(int32_t cmd, size_t params) {
	constexpr int32_t PICKUP = 39406, DOCK = 39500, CALL = 39501;   // DESIGN: order ids whose target is always a unit
	if (params == 0) return OwnTarget::None;
	if (cmd == PICKUP || cmd == DOCK || cmd == CALL) return OwnTarget::Unit;
	if (cmd < 0 || !TerrainTypes::IsPointOrder(cmd)) return OwnTarget::None;
	return params >= 3 ? OwnTarget::Point : OwnTarget::Unit;
}

} // namespace KT1::Core::MatchStart

#endif
