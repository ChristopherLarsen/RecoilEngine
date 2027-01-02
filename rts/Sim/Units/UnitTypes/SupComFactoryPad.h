/* supcom (ECO-012 / FAC: factory pad-free delay): a factory unit def with customParams.supcom_pad_clear (elmos) starts its next
   build once every mobile unit on the build square that is leaving (it has an order, or is driven out) has its centre at least that
   far from the build position; an idle unit, a structure and a feature block as before. Without the key: the stock test (any other object on the build
   square blocks). Unit defs are synced, so the rule is the same on every client. */
#pragma once

#include "System/float3.h"

#include <optional>

class CFactory;
class CUnit;
struct UnitDef;

namespace SupComFactoryPad {
	bool Blocked(const CFactory* factory, const float3& buildPos);
	// FAC-002 v6 R11 (pathing fix 2026-11-25): the turn of the unit on the build point, in heading units, from the factory's unit rules
	// param "supcom_build_spin" (degrees, set by the game when it chooses the exit point; synced); 0 without it
	int BuildSpin(const CFactory* factory);
	// a shipyard (customParams eco_berth_x, eco_berth_z) holds the hull beside its dock (Core/Placement/Berth.h): the way from the
	// build piece to there on the map. A Gantry (eco_tower_z, eco_tower_y) holds a long hull clear in front of its tower, an aircraft too
	// long for that above it. None for every other factory. The models' sizes are the same on every client.
	float3 Berth(const CFactory* factory, const UnitDef* buildeeDef);
	// the height a unit is built at: on the platform (playtest bug 32), where the model has one, not at a build piece on the ground under it
	float OnDeck(const CFactory* factory, const float3& buildPos);
	// supcom (FAC-002 v7 R13): the unit's centre is inside the footprint of the factory that built it. A hull beside its dock starts
	// near the footprint's edge, so at a shipyard it is inside until its own footprint is clear too
	bool Inside(const CUnit* factory, const CUnit* unit);
	// a ground unit asked to move that stands in a finished land or air factory it was not built in leaves it as that factory's own units do:
	// a working factory is solid to every other one, and it stayed on the pad (RR13-OWN, L24249). Sets exitFactoryId, which ends once it is out
	void LetOut(CUnit* unit);
	// playtest bug 32: where a unit still inside `factory` steers to be off its platform on the way to `goal`: past the ramp it was built
	// facing (the one nearest the rally, BuildSpin), else past the one nearest the goal, that nothing stands in front of. No value:
	// straight to the goal (it lies inside, or right in front of that ramp)
	std::optional<float3> WayOut(const CUnit* factory, const CUnit* unit, const float3& goal);
}
