/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Core: abort navigation (SupCom AbortNavigation): what the rule keeps and the pure decisions. No engine include.
// The original's numbers are near but never equal here (TASK 03-090 §2); the categorical rules are exact.

#ifndef KT1_CORE_ABORTNAV_STATE_H
#define KT1_CORE_ABORTNAV_STATE_H

#include <algorithm>
#include <cstdint>
#include <map>
#include <vector>

#include "Game/KT1/Core/Builders/AssistFocus.h"

namespace KT1::Core::AbortNav {

constexpr uint32_t SAVE_VERSION = 1;   // DESIGN: the save's format

struct Values {
	float orderMax = 164.0f;      // DESIGN (§2): elmos from the unload order's point (was 20 map units)
	float goalMax = 21.0f;        // DESIGN (§2): elmos from the navigator goal (was 2.5 map units)
	float heightRatio = 1.52f;    // DESIGN (§2): of the hover height (was 1.5x)
	float stillSpeed = 0.052f;    // DESIGN (§2): elmos per step, given here at 30 a second (Start sets it); slower than this a transport stands still
	int32_t guardSteps = 5;       // DESIGN (§2): steps a player waits between accepted requests (0.52 s; Start sets it)
	template<class A> void Walk(A& a) { a(orderMax, goalMax, heightRatio, stillSpeed, guardSteps); }
};

struct Def {   // a unit def's, elmos
	bool builder = false, command = false;
	float buildDistance = 0;
	float sideX = 0, sideZ = 0;     // footprint sides
	float hover = 49.0f;            // DESIGN (§2): transport hover height; per-def data replaces it
	template<class A> void Walk(A& a) { a(builder, command, buildDistance, sideX, sideZ, hover); }
};

// a def's hover height: the ground-hover key first, else a transport's air load height, else the fallback (03-090)
inline float PickHover(const float* hoverKey, const float* loadKey, float fallback) {
	return hoverKey != nullptr ? *hoverKey : (loadKey != nullptr ? *loadKey : fallback);
}

struct State {
	Values values;
	std::map<int32_t, Def> defs;          // by unit def
	std::map<int32_t, int32_t> lastBy;    // player -> last accepted request's tick
	template<class A> void Walk(A& a) { a(values, defs, lastBy); }
};

// a unit as the rule found it: alive is false for a dead or missing unit
struct Fact {
	int32_t id = 0, def = 0;
	bool alive = false;
	bool navigator = true;  // Static factories build but have no interruptible path.
};

// ENGINEER + COMMAND only; a dead unit is skipped whatever its def
bool Eligible(const Def* d);
std::vector<int32_t> EligibleUnits(const State& s, const std::vector<Fact>& units);

// Only an active guard of an interrupted engineer is refocused. An internal
// follow step can precede the guard, but a player's own move or wait cannot.
template<class Queue>
int32_t RefocusTarget(const Queue& orders, const std::vector<int32_t>& sorted, int guard, int move) {
	constexpr int LOOK = 2;   // one internal follow and its guard
	const int32_t target = KT1::Core::Builders::ActiveGuard(orders, LOOK, guard, move);
	return target >= 0 && std::binary_search(sorted.begin(), sorted.end(), target) ? target : -1;
}

// anti-automation: no accepted request from this player within guardSteps ticks
bool GuardOk(const State& s, int32_t player, int32_t now);
void Stamp(State& s, int32_t player, int32_t now);

// the build gap: centre distance less both larger footprint sides; work starts when it
// is no more than the builder's buildDistance (the reach formula itself is BLD-005's)
float Gap(const Def& builder, const Def& target, float centreDist);

// an unloading transport may drop where it stands: still, close to its order point and
// its navigator goal, and low above that goal
bool TransportMayDrop(const Values& v, float speed, float orderDist, float goalDist, float height, float hover);

// A paced unload uses the order point for both distances and a speed in current sim steps.
bool PacedTransportMayDrop(float speed, float distance, float height, float hover);

} // namespace KT1::Core::AbortNav

#endif
