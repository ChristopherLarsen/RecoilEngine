/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Orders core: the footprint questions behind FootprintProbes.h (ord_orders.lua; LUA-FREE S10). No engine include.

#include "FootprintProbes.h"

#include <algorithm>

#include "MoveTracking.h"
#include "OrdersConfig.h"

namespace KT1::Core::Orders {

namespace {

constexpr float BOX_SHRINK = 1;   // DESIGN: the Lua's StructureAt(px, pz, hx - 1, hz - 1)

// Lua RS.Structs and the loop over it: the immobile units other than `self` whose mid point is within r of (x, z),
// offered with their def facts and place until `hit` says yes
template<class Hit>
bool AnyStructure(const State& state, ProbeWorld& world, const ProbeParams& p, float x, float z, float r, UnitId self,
                  std::vector<UnitId>& scratch, Hit hit) {
	scratch.clear();
	state.structures.Candidates(x, z, r + p.midSlack, scratch);
	for (const UnitId v: scratch) {
		UnitPlace at;
		if (v == self || !world.Place(v, at))
			continue;
		const float dx = at.midX - x;
		const float dz = at.midZ - z;
		if (!(dx * dx + dz * dz <= r * r))
			continue;
		const DefFacts* def = state.Def(at.defId);
		if (def != nullptr && !def->Has(DefFlag::CanMove) && hit(*def, at))
			return true;
	}
	return false;
}

} // namespace

ProbeParams MakeProbeParams(const OrdersConfig& config, float mapX, float mapZ) {
	const BoxedConfig& c = config.boxed;
	ProbeParams p;
	p.directions = c.directions;
	p.beyond = c.beyond_elmo;
	p.shrink = BOX_SHRINK;
	p.structureRadius = c.structure_radius_elmo;
	p.factoryRadius = c.factory_radius_elmo;
	p.insideRadius = c.inside_radius_elmo;
	p.midSlack = c.mid_slack_elmo;
	p.mapX = mapX;
	p.mapZ = mapZ;
	return p;
}

bool StructureAt(const State& state, ProbeWorld& world, const ProbeParams& p, float x, float z, float hx, float hz,
                 UnitId self, std::vector<UnitId>& scratch) {
	return AnyStructure(state, world, p, x, z, p.structureRadius, self, scratch,
		[&](const DefFacts& def, const UnitPlace& at) {
			return !def.Has(DefFlag::Factory) && FootprintsOverlap(x, z, hx, hz, at.x, at.z, def.halfX, def.halfZ);
		});
}

bool InFactory(const State& state, ProbeWorld& world, const ProbeParams& p, UnitId unit, float x, float z,
               std::vector<UnitId>& scratch) {
	return AnyStructure(state, world, p, x, z, p.factoryRadius, unit, scratch,
		[&](const DefFacts& def, const UnitPlace& at) {
			return def.Has(DefFlag::Factory) && InYard(x, z, at.x, at.z, def.halfX, def.halfZ);
		});
}

bool BoxedIn(const State& state, ProbeWorld& world, const ProbeParams& p, UnitId unit, int32_t defID, float x, float z,
             std::vector<UnitId>& scratch) {
	const DefFacts* def = state.Def(defID);
	if (def == nullptr)
		return false;
	const float hx = def->halfX;
	const float hz = def->halfZ;
	const float r = std::max(hx, hz) + p.beyond;
	for (int32_t k = 0; k < p.directions; ++k) {
		float px = 0;
		float pz = 0;
		BoxProbe(k, p.directions, x, z, r, p.trig, px, pz);
		const bool open = px > 0 && pz > 0 && px < p.mapX && pz < p.mapZ
			&& !StructureAt(state, world, p, px, pz, hx - p.shrink, hz - p.shrink, unit, scratch)
			&& world.GroundOpen(defID, px, pz);
		if (open)
			return false;
	}
	return true;
}

bool InsideStructure(const State& state, ProbeWorld& world, const ProbeParams& p, UnitId unit, float x, float z,
                     std::vector<UnitId>& scratch) {
	return AnyStructure(state, world, p, x, z, p.insideRadius, unit, scratch,
		[&](const DefFacts& def, const UnitPlace& at) {
			return InFootprint(x, z, at.x, at.z, def.halfX, def.halfZ);
		});
}

} // namespace KT1::Core::Orders
