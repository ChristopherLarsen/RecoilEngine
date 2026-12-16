/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */

#ifndef KT1_CORE_HUD_CLOCKBAR_CLOCK_H
#define KT1_CORE_HUD_CLOCKBAR_CLOCK_H

#include "Game/KT1/Core/HudKit/Format.h"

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

// 18-116: the full clock truncates fractional seconds, keeps the sign and
// wraps hours at midnight. The compact minutes display remains independent.
inline std::string FullTime(double seconds) {
	const double whole = std::trunc(seconds);
	const int day = static_cast<int>(std::fmod(std::abs(whole), 86400.0));
	return HudKit::Fmt("%s%02d:%02d:%02d", whole < 0.0 ? "-" : "", day / 3600, day / 60 % 60, day % 60);
}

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
