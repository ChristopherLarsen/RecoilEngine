// SPDX-FileCopyrightText: 2026 Christopher Larsen
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <limits>
#include <optional>
#include <string_view>
#include <unordered_map>

namespace KT1::Audio {

class VoiceThrottle {
public:
	VoiceThrottle(double shotGapSeconds, double capGapSeconds)
		: shotGapSeconds(shotGapSeconds)
		, capGapSeconds(capGapSeconds)
	{}

	bool Shot(int army, bool ready, double now);
	bool Cap(int army, double count, std::optional<double> cap, double now);

private:
	struct ShotState {
		bool wasReady = false;
		double last = -std::numeric_limits<double>::infinity();
	};

	struct CapState {
		bool armed = true;
		double last = -std::numeric_limits<double>::infinity();
	};

	double shotGapSeconds;
	double capGapSeconds;
	std::unordered_map<int, ShotState> shots;
	std::unordered_map<int, CapState> caps;
};

int EffectiveVolume(std::string_view configName, int sliderValue, bool paused);

} // namespace KT1::Audio
