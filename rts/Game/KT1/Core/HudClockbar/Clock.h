/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */

#ifndef KT1_CORE_HUD_CLOCKBAR_CLOCK_H
#define KT1_CORE_HUD_CLOCKBAR_CLOCK_H

#include <cmath>
#include <optional>

namespace KT1::Core::HudClockbar {

struct Input {
	float seconds;
	std::optional<float> frozenSeconds;
	float requested;
	float actual;
	bool paused;
	bool canChangeSpeed;
};

struct Readout {
	int minutes;
	int seconds;
	float speed;
	bool lag;
	bool fixed;
	bool paused;
};

inline Readout Project(const Input& input) {
	const float seconds = std::floor(input.frozenSeconds.value_or(input.seconds));
	// DESIGN: the top bar is a minutes/seconds clock, including Lua's modulo semantics.
	constexpr float secondsPerMinute = 60.0f;
	// PLACEHOLDER: preserve the existing hud_score.lua threshold for displaying actual speed.
	constexpr float lagFraction = 0.9f;
	const float minutes = std::floor(seconds / secondsPerMinute);
	const bool lag = !input.paused && input.actual < input.requested * lagFraction;
	return {static_cast<int>(minutes), static_cast<int>(seconds - minutes * secondsPerMinute),
		lag ? input.actual : input.requested, lag, !input.canChangeSpeed, input.paused};
}

} // namespace KT1::Core::HudClockbar

#endif
