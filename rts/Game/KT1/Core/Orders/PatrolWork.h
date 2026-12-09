/* This file is part of the Spring engine (GPL v2 or later), see LICENSE.html */
#pragma once
// ORD-004 v5: what a patrolling (or attack-moving) builder may pick up with the stores as they are. Engine-free.

namespace KT1::Core::Orders {

constexpr float STORE_FULL = 0.999f;       // DESIGN: float slack on a full store
constexpr float STANDING_SPEED = 0.05f;    // DESIGN: elmos per frame below which a unit stands still

struct PatrolWork {
	bool repair = false;    // R3
	bool wrecks = false;    // R5, and standing enemy units with it
	bool objects = false;   // R5: map objects that are no wreck (other store states are open)
};

inline PatrolWork PatrolWorkFor(float massShare, bool energyEmpty, float massGate) {
	return {massShare > massGate && !energyEmpty, massShare < massGate, energyEmpty && massShare >= STORE_FULL};
}

inline bool StandsStill(float vx, float vz) { return vx * vx + vz * vz < STANDING_SPEED * STANDING_SPEED; }

} // namespace KT1::Core::Orders
