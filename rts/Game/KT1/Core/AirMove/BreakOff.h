/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 DS-000034 (air combat break-off): each aircraft carries its own break-off values. PARITY: FAF reads
// Air.BreakOffTrigger / Air.BreakOffDistance per blueprint (map units), and a bomber's weapon script scales them
// with SetBreakOffTriggerMult(2.0) / SetBreakOffDistanceMult(8.0) on a bomb run (DEA0202_Script.lua). Our unit
// data carries the per-aircraft values under the legacy elmo keys air_break_off_trigger and supcom_air_pass_swing;
// the movetype read only the supcom_air_break_off_* keys and fell back to role defaults.

#pragma once

#include <algorithm>

namespace KT1::Core::AirMove {

inline constexpr float BREAK_OFF_UNSET = -1.0f;            // sentinel: the key is absent
inline constexpr float BOMBER_TRIGGER_MULT = 2.0f;         // PARITY: SetBreakOffTriggerMult(2.0)
inline constexpr float BOMBER_DISTANCE_MULT = 8.0f;        // PARITY: SetBreakOffDistanceMult(8.0)

/// map units: the explicit map-unit key wins, then the legacy key (elmos / squareSize), then the role default
inline constexpr float ResolveBreakOff(float mapUnitKey, float legacyElmos, float roleDefault, float squareSize) {
	if (mapUnitKey >= 0.0f) return mapUnitKey;
	if (legacyElmos >= 0.0f && squareSize > 0.0f) return legacyElmos / squareSize;
	return std::max(0.0f, roleDefault);
}

} // namespace KT1::Core::AirMove
