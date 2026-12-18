/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 BuildSteps core: a factory's hold between a finished unit and the next one's start (ECO-012 R3), as game_eco.lua
// has it. Times are fractional steps, as the Lua's frames: the terms hold to within one step of their seconds. No engine
// include.

#ifndef KT1_CORE_BUILD_STEPS_ROLLOFF_H
#define KT1_CORE_BUILD_STEPS_ROLLOFF_H

#include <cstdint>
#include <vector>

#include "Game/KT1/Core/Economy/EconomyTypes.h"

namespace KT1::Core::BuildSteps {

using Core::Economy::UnitId;

struct RolloffTimes {
	float stepsPerSecond = 1;
	float animSteps = 0;           // the finish animation, whole steps
	float checkS = 0;              // between clearance checks (at least one step)
	float restartS = 0;
	float clearAirS = 0;           // an aircraft's own time in place of the clear distance
};

// a finished unit the factory still waits for
struct Watch {
	UnitId unit = -1;
	float x = 0;                   // the factory's position
	float z = 0;
	float radius = 0;              // clear beyond this distance
	float extraS = 0;              // the pair's extra hold
	float idealS = -1;             // below 0: measured on the unit; else clear this long after the release
	float released = 0;
};

// the clearance check just made (for the [ROLL] line)
struct Cleared {
	Watch watch;
	float at = 0;                  // the check's nominal step
};

class Rolloff {
public:
	void Init(int32_t maxUnits, const RolloffTimes& times);
	void SetTimes(const RolloffTimes& times) { this->times = times; }
	const RolloffTimes& Times() const { return times; }
	void Forget(UnitId factory) { factories[static_cast<size_t>(factory)] = {}; }
	float Until(UnitId factory) const { return factories[static_cast<size_t>(factory)].until; }   // the hold's end
	// the finished ground unit the factory still waits to see clear of its pad, else -1 (KT1 F2: the click hit test)
	UnitId Watching(UnitId factory) const {
		if (factory < 0 || static_cast<size_t>(factory) >= factories.size()) return -1;
		const State& s = factories[static_cast<size_t>(factory)];
		return s.watching ? s.watch.unit : -1;
	}

	// a unit of a gap factory was started: an idle factory shows progress only after the restart
	void Started(UnitId factory, float now);
	void ReleasedAir(UnitId factory, float now, float extraS);
	void ReleasedOnGround(UnitId factory, const Watch& watch);
	void ReleasedFixed(UnitId factory, float now, float rolloffS);   // no pad: the unit's own rolloff time

	// whether the factory still holds. `where(unit, x, z)`: false when the unit is gone or dead, else its position.
	// True in `cleared`'s place when this call saw the unit clear.
	template<class Where> bool Holding(UnitId factory, float now, Where&& where, Cleared* cleared = nullptr) {
		State& s = factories[static_cast<size_t>(factory)];
		if (s.watching && now >= s.nextCheck) {
			const float nominal = s.nextCheck;
			s.nextCheck = nominal + CheckSteps();
			float x = 0;
			float z = 0;
			bool clear = !where(s.watch.unit, x, z);
			if (!clear) {
				if (s.watch.idealS >= 0) {   // REQ ECO-012 v10: clearance on the ideal motion, not the real side step
					clear = nominal >= s.watch.released + Steps(s.watch.idealS);
				} else {
					const float dx = x - s.watch.x;
					const float dz = z - s.watch.z;
					clear = dx * dx + dz * dz > s.watch.radius * s.watch.radius;
				}
			}
			if (clear) {
				if (cleared != nullptr) *cleared = {s.watch, nominal};
				s.watching = false;
				s.until = nominal + Steps(s.watch.extraS) + Steps(times.restartS);   // R3 (d) the extra hold, (e) the restart
			}
		}
		return s.watching || s.until > now;
	}

private:
	friend struct SaveAccess;   // a saved game (BuildStepsSave.h)
	struct State {
		Watch watch;
		float nextCheck = 0;
		float until = 0;
		bool watching = false;
	};
	float Steps(float seconds) const { return seconds * times.stepsPerSecond; }
	float CheckSteps() const;

	RolloffTimes times;
	std::vector<State> factories;
};

} // namespace KT1::Core::BuildSteps

#endif
