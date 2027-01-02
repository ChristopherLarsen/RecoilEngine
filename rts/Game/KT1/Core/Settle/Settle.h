/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Settle core: a unit that makes its income only while it stands settled on the ground. No engine include.
//
// DESIGN (owner, 2027-01-01, the T4 mobile generators): a move order ends the income at once; a unit that has stood still for its
// def's settle time settles and makes its income again. Being pushed, carried, stunned or unfinished is not standing still. A new
// unit, and one just set down, waits the same time.
// Settled, its body goes down for the def's rise time; else it comes up again, as far as it had gone down. From the start of a move it
// neither drives nor turns until it is all the way up (owner, 2027-01-02). An order alone does not hold it: a step of a queued route that
// ended short of its point, with the unit settled there, still has to run out (Core/Orders, RunWaypoint).

#ifndef KT1_CORE_SETTLE_H
#define KT1_CORE_SETTLE_H

#include <cmath>
#include <cstdint>
#include <map>

#include "Game/KT1/Core/Common/PerStep.h"
#include "Game/KT1/Core/Registry/SaveChunks.h"

namespace KT1::Core::Settle {

constexpr uint32_t SAVE_VERSION = 1;   // DESIGN: bump when what State::Save writes changes
constexpr int32_t NOT_STILL = -1;
constexpr float DRIFT = 0.5f;          // DESIGN: elmos from where it came to rest; further, something moved it, however slowly

// DESIGN: a unit moves above 0.01 elmos a step of 30 a second (its velocity squared is given, in elmos a step)
constexpr bool Moves(float speedSq, int32_t stepsPerSecond) { return speedSq > PerStep::SpeedSq(0.0001f, stepsPerSecond); }

constexpr bool Ready(bool unfinished, bool stunned, bool carried) { return !unfinished && !stunned && !carried; }

// seconds to whole steps; at least one, so that a unit never settles in the step it stops
inline int32_t WaitSteps(float seconds, int32_t stepsPerSecond) {
	const int32_t steps = static_cast<int32_t>(std::floor(seconds * static_cast<float>(stepsPerSecond) + 0.5f));   // DESIGN: round half up
	return steps > 1 ? steps : 1;
}

// the rise time; none: it drives at once
inline int32_t RiseSteps(float seconds, int32_t stepsPerSecond) { return seconds > 0 ? WaitSteps(seconds, stepsPerSecond) : 0; }

struct Input {                         // what the sim says about a unit this step
	bool ready = false;            // Ready(): may it settle at all
	bool moving = false;           // it is under way, or has speed
	float x = 0, z = 0;            // where it stands, elmos
};

struct Unit {
	int32_t stillSince = NOT_STILL;   // the step it came to rest
	bool settled = false;
	float x = 0, z = 0;               // where it came to rest
	int32_t down = 0;                 // steps its body has gone down
	bool held = false;                // it may not drive or turn
};

struct State {
	std::map<int32_t, Unit> units;    // ordered: determinism

	// one step for one unit; true: its income changes now (settled says which way), or this is the unit's first step
	bool Step(int32_t unit, const Input& in, int32_t step, int32_t waitSteps, int32_t riseSteps = 0);
	bool Settled(int32_t unit) const {
		const auto it = units.find(unit);
		return it != units.end() && it->second.settled;
	}
	bool Held(int32_t unit) const {
		const auto it = units.find(unit);
		return it != units.end() && it->second.held;
	}

	// a move starts in the middle of a step, after Step: held at once while the body is down, not a step later; true: held
	bool Hold(int32_t unit);

	void Save(Registry::Writer& out) const;
	bool Load(Registry::Reader& in);
};

} // namespace KT1::Core::Settle

#endif
