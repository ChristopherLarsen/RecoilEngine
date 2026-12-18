/* This file is part of the Spring engine (GPL v2 or later), see LICENSE.html */
#pragma once
// ORD-004 v6: what a patrolling (or attack-moving) builder may pick up with the stores as they are. Engine-free.

namespace KT1::Core::Orders {

constexpr float STORE_FULL = 0.999f;       // DESIGN: float slack on a full store
constexpr float STANDING_SPEED = 0.05f;    // DESIGN: elmos per frame below which a unit stands still
constexpr float ENERGY_NEAR_FULL = 0.75f;  // PARITY: CUnitPatrolTask prop gate, stored > 0.75 * max
constexpr float GATE_SLACK = 0.001f;       // DESIGN: float slack at the mass gate; at the gate both repair and wreck reclaim run (G0-ORD v4: 0.77)

// 11-106: the start region only restricts work while no-rush is active.
struct PatrolArea {
	float x = 0, z = 0, radius = 0;
	bool Contains(float px, float pz) const {
		const float dx = px - x, dz = pz - z;
		return radius <= 0 || dx * dx + dz * dz <= radius * radius;
	}
};

struct PatrolWork {
	bool repair = false;    // R3: mass at or above the gate, energy above its gate
	bool wrecks = false;    // R5: mass at or below the gate, any energy
	bool objects = false;   // R5: some store has room, so some feature may be worth reclaiming
	bool massRoom = false;  // the mass store is at or below the mass gate. DESIGN deviation: the original calls mass near full
	                        // above 0.75 of storage; KT1 keeps the owner's 0.77 gate (G0-ORD v4), so 0.75..0.77 still takes mass
	bool energyRoom = false;// the energy store is not near full (original: > 0.75 of storage is near full)
	bool enemies = false;   // R5: standing enemy units, at every store level
};

inline PatrolWork PatrolWorkFor(float massShare, float energyShare, bool energyEmpty, float massGate, float energyGate) {
	PatrolWork w;
	w.repair = massShare >= massGate - GATE_SLACK && !energyEmpty && energyShare > energyGate;
	w.wrecks = massShare <= massGate + GATE_SLACK;
	w.massRoom = w.wrecks;
	w.energyRoom = energyEmpty || energyShare <= ENERGY_NEAR_FULL;
	w.objects = w.massRoom || w.energyRoom;
	w.enemies = true;
	return w;
}

// PARITY (CUnitPatrolTask prop branch): with both stores roomy any reclaimable feature; else only one that yields a
// resource whose store has room (a tree's energy with the mass store full)
inline bool WorthReclaiming(const PatrolWork& w, float mass, float energy) {
	if (w.massRoom && w.energyRoom) return true;
	return (w.massRoom && mass > 0.0f) || (w.energyRoom && energy > 0.0f);
}

inline bool StandsStill(float vx, float vz) { return vx * vx + vz * vz < STANDING_SPEED * STANDING_SPEED; }

} // namespace KT1::Core::Orders
