/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Projectiles core: beam collision cadence (07-004, CMB-013 v1). Engine-free: the firing weapon
// drives one cadence per beam and asks Tick() each step; a true answer means run this step's collision
// check. The original counts in its 10/s ticks (10.5/s here, delays near but never equal: 0.05 -> 0.052 s,
// 0.1 -> 0.104 s, 0.2 -> 0.21 s, and 0 stays 0). Checks fall every interval+1 ticks - never every tick by
// accident - however the host's step rate differs.

#ifndef KT1_CORE_PROJECTILES_BEAMCADENCE_H
#define KT1_CORE_PROJECTILES_BEAMCADENCE_H

#include <algorithm>
#include <cstdint>

#include "Game/KT1/Core/Common/Rate.h"

namespace KT1::Core::Projectiles {

// the step interval for a beam delay in seconds: int(delay * 10.5) ticks at the original rate, the period
// (ticks + 1) back in steps, minus one. At 30 steps/s: 0 / 0.052 s -> 2, 0.104 s -> 5, 0.21 s -> 8
inline int32_t BeamIntervalSteps(float delaySeconds) {
	const int32_t intervalTicks = std::max<int32_t>(0, static_cast<int32_t>(delaySeconds * 10.5f));
	return Rate::Every((intervalTicks + 1) / 10.5) - 1;
}

// One activation in the HUD. The first frame counts immediately, including
// when the active window ends before the next scheduled event.
inline int32_t DisplayPulses(float activeSeconds, float delaySeconds) {
	const int32_t frames = std::max(1, static_cast<int32_t>(activeSeconds * Rate::StepsPerSecond()));
	return 1 + (frames - 1) / (BeamIntervalSteps(delaySeconds) + 1);
}

// how a finished check lands against the current target (the original's Hit=0, Miss=1, Irrelevant=2):
// a hit on the target itself outranks everything; any other stop by a projectile or shield is
// irrelevant to this shot; anything else is a clean miss
enum class BeamEvent { Hit = 0, Miss = 1, Irrelevant = 2 };

inline BeamEvent BeamEventOf(bool hitTarget, bool stoppedByNonUnit) {
	if (hitTarget) return BeamEvent::Hit;
	return stoppedByNonUnit ? BeamEvent::Irrelevant : BeamEvent::Miss;
}

// one beam's check counter. intervalSteps < 0 means the weapon carries no beam_interval: cadence off.
// Enable primes the counter at the interval, so the next Tick checks at once; Disable leaves the
// counter where it stands. While disabled no Tick checks.
struct BeamCadence {
#if defined(USING_CREG)
	// engine builds only (BeamLaser.h includes this after Weapon.h): creg like float3, bound in
	// BeamLaser.cpp. Engine-free tests see the plain struct; this header includes nothing of creg.
	CR_DECLARE_STRUCT(BeamCadence)
#endif
	int32_t intervalSteps = -1;
	int32_t counter = 0;
	bool enabled = false;

	// one step: true exactly when a check is due this step (every intervalSteps+1 steps while enabled)
	bool Tick() {
		if (!enabled) return false;
		const int32_t old = counter;
		++counter;
		if (old < intervalSteps) return false;
		counter = 0;
		return true;
	}

	void Enable() {
		enabled = true;
		counter = intervalSteps;
	}

	void Disable() { enabled = false; }
};

} // namespace KT1::Core::Projectiles

#endif
