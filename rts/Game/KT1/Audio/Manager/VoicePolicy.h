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
	VoiceThrottle(float shotGapSeconds, float capGapSeconds)
		: shotGapSeconds(shotGapSeconds)
		, capGapSeconds(capGapSeconds)
	{}

	bool Shot(int army, bool ready, float now);
	bool Cap(int army, float count, std::optional<float> cap, float now);

private:
	struct ShotState {
		bool wasReady = false;
		float last = -std::numeric_limits<float>::infinity();
	};

	struct CapState {
		bool armed = true;
		float last = -std::numeric_limits<float>::infinity();
	};

	float shotGapSeconds;
	float capGapSeconds;
	std::unordered_map<int, ShotState> shots;
	std::unordered_map<int, CapState> caps;
};

bool MutedWhenPaused(std::string_view configName);
float EffectiveVolume(std::string_view configName, float sliderValue, bool paused);

} // namespace KT1::Audio
