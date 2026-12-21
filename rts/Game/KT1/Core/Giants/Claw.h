/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Giants core: the reach and the pull of the tractor claw (port 13-028). Engine-free, in elmos.

#ifndef KT1_CORE_GIANTS_CLAW_H
#define KT1_CORE_GIANTS_CLAW_H

#include <algorithm>

namespace KT1::Core::Giants {

constexpr float MAP_UNIT = 8;                   // REQ OUT-0001: elmos of a map unit
constexpr float CLAW_RANGE = 30 * MAP_UNIT;     // PARITY:units ual0401 weapons 2 and 3, MaxRadius
constexpr float CLAW_MIN = 2 * MAP_UNIT;        // PARITY:units ual0401 weapons 2 and 3, MinRadius

// PARITY:lua ADFTractorClaw SliderVelocity: map units a second (a slider in world units), by the target's tier
inline float ClawSpeed(int tier) {
	if (tier <= 1) return 16 * MAP_UNIT;
	return (tier == 2 ? 13 : 10) * MAP_UNIT;
}

// whether a unit at this squared distance is between the claw's two ranges
inline bool ClawReaches(float sqDistance, float lo, float hi) { return sqDistance >= lo * lo && sqDistance <= hi * hi; }

// how far a held unit moves in one frame: speed in elmos a second, never past the giant
inline float ClawStep(float speed, float distance, int fps) { return std::min(speed / fps, distance); }

} // namespace KT1::Core::Giants

#endif
