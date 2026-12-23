/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Abilities core: where a teleport lands (port 13-064). PARITY-VALUES
// The asked spot when the unit can stand there; else the first free spot on growing square rings around it.
#ifndef KT1_CORE_ABILITIES_TELEPORT_LANDING_H
#define KT1_CORE_ABILITIES_TELEPORT_LANDING_H

#include <cmath>
#include <functional>

#include "Game/KT1/Core/TerrainTypes/TerrainTypes.h"

namespace KT1::Core::Abilities {

constexpr int TELEPORT_ORDER = 39260;
constexpr unsigned int LEG_DISTANCE = 3; // optional fourth parameter, elmos

// CMD-008 R5: price a queued jump against its predecessor when issued.
// The actual landing may move to a nearby free spot. Keep the distance
// with the command across pauses, queue edits and saves, and never trust
// a value supplied by the client or copied from another unit's route.
template<class Cmd, class Iterator>
void PriceQueuedTeleport(Cmd& cmd, Iterator first, Iterator at, int move) {
	if (cmd.GetID() != TELEPORT_ORDER || cmd.GetNumParams() < LEG_DISTANCE) return;
	float distance = -1;
	while (at != first) {
		const auto& previous = *--at;
		if ((previous.GetID() != move && previous.GetID() != TELEPORT_ORDER)
			|| previous.IsInternalOrder() || previous.GetNumParams() < LEG_DISTANCE) continue;
		const float dx = cmd.GetParam(0) - previous.GetParam(0);
		const float dz = cmd.GetParam(2) - previous.GetParam(2);
		const float dy = cmd.GetParam(1) - previous.GetParam(1);
		distance = std::sqrt(dx * dx + dy * dy + dz * dz);   // PARITY: the original prices VDist3, height counts
		break;
	}
	if (cmd.GetNumParams() > LEG_DISTANCE) cmd.SetParam(LEG_DISTANCE, distance);
	else if (distance >= 0) cmd.PushParam(distance);
}

constexpr int LANDING_PROBES = 900;    // PARITY:G0-CMD (the original gives up after this many tries)
constexpr float LANDING_STEP = 8;      // DESIGN: elmos between tries, one map square

struct Landing { bool found = false; float x = 0, z = 0; };

// The blocking map clips its search to the map. A clipped footprint cannot
// be used to land, even if every remaining square is empty.
inline bool LandingAxisFits(float position, int cells, int low, int high, int cellSize) {
	return position >= static_cast<float>(low * cellSize) && position < static_cast<float>((cells - high) * cellSize);
}

// Test the same asymmetric move squares against scripted map limits as
// against the full map above. An even footprint has an extra low square.
inline bool LandingInBounds(const TerrainTypes::PlayableRect& area, float x, float z,
	int lowX, int highX, int lowZ, int highZ, int cellSize) {
	return area.Contains(x - lowX * cellSize, z - lowZ * cellSize)
		&& area.Contains(x + highX * cellSize, z + highZ * cellSize);
}

// free(x, z): the unit may stand there (on the map, ground it can use, no structure or prop in the way). Tries the spot, then
// ring 1 (8 spots), ring 2 (16), ... in a fixed order, so every client picks the same spot.
Landing FindLanding(float x, float z, const std::function<bool(float, float)>& free,
	int probes = LANDING_PROBES, float step = LANDING_STEP);

// from the unit to the place it lands on, 3D
inline float JumpDistance(float ux, float uy, float uz, float x, float y, float z) {
	const float dx = x - ux, dy = y - uy, dz = z - uz;
	return std::sqrt(dx * dx + dy * dy + dz * dz);
}

// PARITY: lua sim/Unit.lua:4768-4776 (MO14 f): a place less than `margin` (1 mu) inside is refused, with no charge: on the low side
// inside the map's own edge (location < 1), on the high side inside the playable area's
inline bool GoalInPlay(const TerrainTypes::PlayableRect& area, float x, float z, float mapX, float mapZ, float margin) {
	const TerrainTypes::PlayableRect r = area.bounded ? area : TerrainTypes::PlayableRect{true, 0, 0, mapX, mapZ};
	return x >= margin && x <= r.x1 - margin && z >= margin && z <= r.z1 - margin;
}

// Where the charge ends. PARITY:faf-re CUnitCallTeleport.cpp:616-628 (MO14): the place was chosen at its start and is not tested
// again, so a structure finished there since does not move it. A save from before 11 holds the asked spot: it is searched now.
inline Landing EndLanding(bool placed, float x, float z, const std::function<bool(float, float)>& free) {
	return placed ? Landing{true, x, z} : FindLanding(x, z, free);
}

}

#endif
