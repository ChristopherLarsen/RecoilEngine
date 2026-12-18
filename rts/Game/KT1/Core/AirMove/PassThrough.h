/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 KT1-WRAP-1414 (L20208 air): an aircraft flying through a queued travel point reaches it within one second of
// its top speed, so a winged plane on Patrol does not orbit a point it passed. PARITY: CUnitMotion::AtTarget widens
// its tolerance to Air.MaxAirspeed (a quarter of it when not winged) while the steering keeps top speed, which
// Unit::UpdateSpeedThroughStatus sets when the current and the next order both travel. A final goal keeps the
// steering tolerance.

#pragma once

#include <algorithm>

namespace KT1::Core::AirMove {

inline constexpr float NON_WINGED_SCALE = 0.25f;   // PARITY: kNonWingedSpeedScale

/// planar distance to the point; base: the steering tolerance; topPerSecond: elmos flown in a second at top speed
inline constexpr float PassTolerance(float base, bool speedThrough, bool winged, float topPerSecond) {
	if (!speedThrough) return base;
	return std::max(base, winged ? topPerSecond : topPerSecond * NON_WINGED_SCALE);
}

inline constexpr bool PassedPoint(float planarDist, float base, bool speedThrough, bool winged, float topPerSecond) {
	return planarDist <= PassTolerance(base, speedThrough, winged, topPerSecond);
}

} // namespace KT1::Core::AirMove
