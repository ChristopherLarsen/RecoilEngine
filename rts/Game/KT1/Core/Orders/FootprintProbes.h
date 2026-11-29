/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Orders core: the three footprint questions of the move tracking (ord_orders.lua BoxedIn, InFactory,
// InsideStructure with RS.Structs and StructureAt; REQ PTH-004 v3 R5), over State::structures and State::defs. The
// adapter answers where a unit stands and whether the ground lets a def stand somewhere. No engine include.
//
// The adapter keeps State::structures: Add at a unit's creation (and for every unit at game start) when its def cannot
// move, with the base position; State::Forget removes it.

#ifndef KT1_CORE_ORDERS_FOOTPRINT_PROBES_H
#define KT1_CORE_ORDERS_FOOTPRINT_PROBES_H

#include <cstdint>
#include <vector>

#include "GuardRules.h"      // Trig
#include "OrdersState.h"

namespace KT1::Core::Orders {

struct OrdersConfig;

struct UnitPlace {
	int32_t defId = 0;
	float x = 0, z = 0;              // the base position
	float midX = 0, midZ = 0;        // the mid point (the Lua's cylinder test)
};

class ProbeWorld {
public:
	virtual ~ProbeWorld() = default;
	virtual bool Place(UnitId unit, UnitPlace& out) = 0;   // false: no such unit
	// Spring.TestMoveOrder(defID, x, GroundHeight(x, z), z, 0, 0, 0, true, false, false): terrain only
	virtual bool GroundOpen(int32_t defID, float x, float z) = 0;
};

struct ProbeParams {
	int32_t directions = 0;
	float beyond = 0;                // elmos, as are the rest
	float shrink = 0;                // the unit's box at a probe is this much smaller per half side
	float structureRadius = 0;
	float factoryRadius = 0;
	float insideRadius = 0;
	float midSlack = 0;
	float mapX = 0, mapZ = 0;
	Trig trig;                       // set by the caller after MakeProbeParams
};
ProbeParams MakeProbeParams(const OrdersConfig& config, float mapX, float mapZ);

// Each call empties and fills `scratch`; (x, z) is where the box or the unit stands.
// a structure other than `self`, not a factory (its yard is open), overlaps a box of half sides hx, hz at (x, z)
bool StructureAt(const State& state, ProbeWorld& world, const ProbeParams& p, float x, float z, float hx, float hz,
                 UnitId self, std::vector<UnitId>& scratch);
// the unit stands in a factory's footprint
bool InFactory(const State& state, ProbeWorld& world, const ProbeParams& p, UnitId unit, float x, float z,
               std::vector<UnitId>& scratch);
// enclosed: every direction one square beyond the footprint is off the map, taken by a structure or refused by the ground
bool BoxedIn(const State& state, ProbeWorld& world, const ProbeParams& p, UnitId unit, int32_t defID, float x, float z,
             std::vector<UnitId>& scratch);
// the unit stands inside the footprint of a structure
bool InsideStructure(const State& state, ProbeWorld& world, const ProbeParams& p, UnitId unit, float x, float z,
                     std::vector<UnitId>& scratch);

} // namespace KT1::Core::Orders

#endif
