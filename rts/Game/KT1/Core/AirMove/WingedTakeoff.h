/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 MOV-013 v4 R2, winged takeoff. PARITY-VALUES

#pragma once

#include <algorithm>
#include <array>
#include <cstddef>

namespace KT1::Core::AirMove {

// Per-tick rise between the first stationary tick and level flight.
// Accumulate once so a sim step can straddle any number of reference ticks.
inline constexpr auto LiftHeights = [] {
	constexpr std::array rises{
		0.14f, 0.41f, 0.63f, 0.81f, 0.95f, 0.95f, 0.84f, 0.75f, // PARITY:G0-MOVE accept.air.climb_examples
		0.67f, 0.62f, 0.58f, 0.54f, 0.50f, 0.47f, 0.44f, 0.41f, // PARITY:G0-MOVE accept.air.climb_examples
		0.37f, 0.33f, 0.29f, 0.25f, 0.20f, 0.15f, 0.11f, 0.06f  // PARITY:G0-MOVE accept.air.climb_examples
	};
	std::array<float, rises.size() + 1> heights{};
	for (std::size_t i = 0; i < rises.size(); ++i) heights[i + 1] = heights[i] + rises[i];
	return heights;
}();

inline float LiftFraction(float tick)
{
	const auto i = static_cast<std::size_t>(tick);
	if (i >= LiftHeights.size() - 1) return 1.0f;
	return (LiftHeights[i] + (tick - static_cast<float>(i)) * (LiftHeights[i + 1] - LiftHeights[i])) / LiftHeights.back();
}

// DESIGN: only the shape is measured. Keep the unit's own time to cruise
// (height / climb rate), including the first tenth of a second without lift.
// phase counts reference ticks, or -1 outside takeoff. Rates are per frame.
inline float WingedLift(float& phase, float height, float climb, int fps)
{
	if (phase < 0.0f || height <= 0.0f || climb <= 0.0f) return climb;
	const float pause = static_cast<float>(fps) / 10.0f; // REQ MOV-013-A first 0.1 s
	if (phase < 1.0f) {
		phase = std::min(1.0f, phase + 1.0f / pause);
		return 0.0f;
	}
	constexpr float ticks = static_cast<float>(LiftHeights.size() - 1);
	const float from = phase - 1.0f;
	const float to = std::min(ticks, from + ticks / std::max(1.0f, height / climb - pause));
	phase = to >= ticks ? -1.0f : to + 1.0f;
	return height * (LiftFraction(to) - LiftFraction(from));
}

} // namespace KT1::Core::AirMove
