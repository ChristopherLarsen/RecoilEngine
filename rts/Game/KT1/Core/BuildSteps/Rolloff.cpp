/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 BuildSteps core: see Rolloff.h.

#include "Rolloff.h"

#include <algorithm>

namespace KT1::Core::BuildSteps {

void Rolloff::Init(int32_t maxUnits, const RolloffTimes& times) {
	this->times = times;
	factories.assign(static_cast<size_t>(maxUnits), {});
}

float Rolloff::CheckSteps() const { return std::max(1.0f, Steps(times.checkS)); }

void Rolloff::Started(UnitId factory, float now) {
	State& s = factories[static_cast<size_t>(factory)];
	// a queued unit is created during the previous hold: no second restart
	if (s.until <= now && !s.watching) s.until = now + Steps(times.restartS);
}

void Rolloff::ReleasedAir(UnitId factory, float now, float extraS) {
	factories[static_cast<size_t>(factory)].until = now + times.animSteps + Steps(times.clearAirS + extraS + times.restartS);
}

void Rolloff::ReleasedOnGround(UnitId factory, const Watch& watch) {
	State& s = factories[static_cast<size_t>(factory)];
	s.watch = watch;
	s.watching = true;
	s.nextCheck = watch.released + times.animSteps;   // checked at release, then every interval
}

void Rolloff::ReleasedFixed(UnitId factory, float now, float rolloffS) {
	factories[static_cast<size_t>(factory)].until = now + Steps(rolloffS);
}

} // namespace KT1::Core::BuildSteps
