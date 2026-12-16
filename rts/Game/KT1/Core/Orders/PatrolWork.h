/* This file is part of the Spring engine (GPL v2 or later), see LICENSE.html */
#pragma once
// ORD-004 v6: what a patrolling (or attack-moving) builder may pick up with the stores as they are. Engine-free.

namespace KT1::Core::Orders {

constexpr float STORE_FULL = 0.999f;       // DESIGN: float slack on a full store
constexpr float STANDING_SPEED = 0.05f;    // DESIGN: elmos per frame below which a unit stands still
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
	bool objects = false;   // R5: map objects that are no wreck: as wrecks, and with energy empty and mass full (case M)
	bool enemies = false;   // R5: standing enemy units, at every store level
};

inline PatrolWork PatrolWorkFor(float massShare, float energyShare, bool energyEmpty, float massGate, float energyGate) {
	PatrolWork w;
	w.repair = massShare >= massGate - GATE_SLACK && !energyEmpty && energyShare > energyGate;
	w.wrecks = massShare <= massGate + GATE_SLACK;
	w.objects = w.wrecks || (energyEmpty && massShare >= STORE_FULL);
	w.enemies = true;
	return w;
}

inline bool StandsStill(float vx, float vz) { return vx * vx + vz * vz < STANDING_SPEED * STANDING_SPEED; }

} // namespace KT1::Core::Orders
