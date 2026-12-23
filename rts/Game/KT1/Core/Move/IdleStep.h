/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// What a standing ground unit's pre-collision step would change: nothing, when every fact below holds. The step is then not
// taken; it is the same result, not a longer sleep (the unit is still looked at on every tick it was looked at before).
#pragma once
#include <cmath>

namespace KT1::Core::Move {
	// Whether a standing unit's movement update is left out in this step (SupComHalfRate, PRF-002). The original updates every unit in
	// every tick, 0.1 s: so every other step is left out only where two steps are no longer than a tick. At 30 steps a second a
	// standing unit updates 15 times a second; at 10 it updates in every step, as in the original.
	constexpr bool IdleOffStep(int unit, int frame, int stepsPerSecond) {
		constexpr int TICKS_A_SECOND = 10;   // REQ OUT-0001: the original's
		return stepsPerSecond >= 2 * TICKS_A_SECOND && ((unit + frame) & 1) != 0;
	}

	struct PreStepFacts {
		bool idle = false;            // SupComHalfRate's idle test, health unchanged, its idle run full
		bool quiet = false;           // no path, no arrival or failure waiting, no push
		bool waypointsSynced = false; // the plan's waypoints are the synced ones, bit for bit
		bool pathStepEmpty = false;   // the path manager does nothing for a unit without a path (QTPFS)
		bool falling = false, onSlope = false;   // onSlope: too steep for its slide tolerance, so it starts to skid
		bool movingBit = false, reversing = false;
		float oldSpeed = 0.0f, newSpeed = 0.0f, currentSpeed = 0.0f, deltaSpeed = 0.0f;
	};
	inline bool PreStepChangesNothing(const PreStepFacts& f) {
		return f.idle && f.quiet && f.waypointsSynced && f.pathStepEmpty && !f.falling && !f.onSlope && !f.movingBit && !f.reversing
			&& f.oldSpeed == 0.0f && f.newSpeed == 0.0f && f.currentSpeed == 0.0f && f.deltaSpeed == 0.0f && !std::signbit(f.deltaSpeed);
	}
}
