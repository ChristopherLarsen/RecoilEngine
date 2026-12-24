/* This file is part of the Spring engine (GPL v2 or later), see LICENSE.html */
#pragma once
// ORD-004 v6: what a patrolling (or attack-moving) builder may pick up with the stores as they are. Engine-free.

#include "Game/KT1/Core/Common/Rate.h"
#include "Game/KT1/Core/MatchStart/NoRush.h"

namespace KT1::Core::Orders {

constexpr float STORE_FULL = 0.999f;       // DESIGN: float slack on a full store
constexpr float STANDING_SPEED = 0.05f;    // DESIGN: elmos per step of 30 a second below which a unit stands still
constexpr float STORE_NEAR_FULL = 0.75f;   // PARITY: CUnitPatrolTask prop gate, stored > 0.75 * max, mass and energy alike

// 11-106: the start region only restricts work while no-rush is active.
using PatrolArea = MatchStart::NoRush;

struct PatrolWork {
	bool repair = false;    // R3: both stores above their gates; exactly at one is not enough
	bool wrecks = false;    // R5: mass at or below the gate, any energy
	bool objects = false;   // R5: some store has room, so some feature may be worth reclaiming
	bool massRoom = false;  // the mass store is not near full (original: > 0.75 of storage is near full; owner 2026-12-18)
	bool energyRoom = false;// the energy store is not near full (original: > 0.75 of storage is near full)
	bool enemies = false;   // R5: standing enemy units, at every store level
};

// PARITY: CUnitPatrolTask.cpp:575-578, 674: near full is stored > 0.75 x max for both stores, and a repair needs both near full
inline PatrolWork PatrolWorkFor(float massShare, float energyShare, bool energyEmpty, float massGate, float energyGate) {
	PatrolWork w;
	w.repair = massShare > massGate && !energyEmpty && energyShare > energyGate;
	w.wrecks = massShare <= massGate;
	w.massRoom = massShare <= STORE_NEAR_FULL;
	w.energyRoom = energyEmpty || energyShare <= STORE_NEAR_FULL;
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

inline bool StandsStill(float vx, float vz) {
	const float standing = Rate::Speed30(STANDING_SPEED);
	return vx * vx + vz * vz < standing * standing;
}

} // namespace KT1::Core::Orders
