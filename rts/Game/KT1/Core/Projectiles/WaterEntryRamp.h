/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Projectiles core: a torpedo or depth charge that stops at the water surface and speeds up again
// (depth-charge-water-entry). Engine-free. The original (community patch) sets the velocity to 0 on water
// entry and the acceleration to 0.5, then a thread forked at entry raises it to k = 1..6 map units/s^2, one
// step every `stepSeconds` after an optional `delaySeconds` (AANDepthCharge03, AANTorpedo03: 0 and 0.2 s;
// TANAnglerTorpedo06, CANTorpedoNanite03: 0.1 and 0.1 s). That keeps the shot off the floor of shallow water.
// Weapons opt in with customParams water_entry_ramp_step (seconds) and water_entry_ramp_delay.

#ifndef KT1_CORE_PROJECTILES_WATERENTRYRAMP_H
#define KT1_CORE_PROJECTILES_WATERENTRYRAMP_H

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace KT1::Core::Projectiles {

struct WaterEntryRamp {
	static constexpr float MU = 8.0f;          // REQ OUT-0001: elmos of a map unit
	static constexpr float FIRST_ACCEL = 0.5f; // map units/s^2 from entry to the first step
	static constexpr int32_t LAST_STEP = 6;

	float delaySeconds = 0.0f;
	float stepSeconds = 0.0f;   // 0 or less: off, the shot keeps its entry speed

	bool On() const { return stepSeconds > 0.0f; }

	// map units/s^2, t seconds after entry
	float AccelMu(float t) const {
		const int32_t k = static_cast<int32_t>(std::floor((t - delaySeconds) / stepSeconds + 1e-4f));
		const int32_t step = std::clamp<int32_t>(k, 0, LAST_STEP);
		return (step == 0) ? FIRST_ACCEL : static_cast<float>(step);
	}

	// the speed, in elmos per step, after the step that is `stepsInWater` steps after entry (0: the entry
	// step, which first drops the speed to 0). Never above maxSpeed (elmos per step).
	float Next(float speed, int32_t stepsInWater, float maxSpeed, int32_t stepsPerSecond) const {
		if (stepsInWater <= 0)
			speed = 0.0f;
		const float sps = static_cast<float>(stepsPerSecond);
		const float t = static_cast<float>(std::max<int32_t>(0, stepsInWater)) / sps;
		return std::min(maxSpeed, speed + AccelMu(t) * MU / (sps * sps));
	}
};

} // namespace KT1::Core::Projectiles

#endif
