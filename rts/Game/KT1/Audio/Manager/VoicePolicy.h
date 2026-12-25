// SPDX-FileCopyrightText: 2026 Christopher Larsen
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <limits>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>

namespace KT1::Audio {

// 23-010: pause the deadlines of cues, voice requests and repeating
// ambience passes with their sources. UI feedback keeps its own wall clock.
class PlaybackClock {
public:
	float Read(float now) const { return pausedAt.value_or(now) - held; }
	bool Paused() const { return pausedAt.has_value(); }
	bool SetPaused(bool paused, float now) {
		if (paused == Paused()) return false;
		if (paused) pausedAt = now;
		else {
			held += now - *pausedAt;
			pausedAt.reset();
		}
		return true;
	}
private:
	std::optional<float> pausedAt;
	float held = 0;
};

class VoiceThrottle {
public:
	VoiceThrottle(float shotGapSeconds, float capGapSeconds)
		: shotGapSeconds(shotGapSeconds)
		, capGapSeconds(capGapSeconds)
	{}

	// The overcharge-ready line. unit: the selected unit that has the shot, -1 none; ready: it can fire it now (stored power,
	// not paused). PARITY: lua.nx2 lua/ui/game/orders.lua:1023-1046: the line comes when the selected unit's button turns
	// enabled. A newly selected unit's button starts enabled, so what it already has is no news.
	bool Shot(int army, int unit, bool ready, float now);
	bool Cap(int army, float count, std::optional<float> cap, float now);
	bool Lock(int army, std::string_view kind, float now);   // true: the line may play (and is stamped)

private:
	struct ShotState {
		int unit = -1;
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
	std::map<std::pair<int, std::string>, float> lines;   // army + kind -> last played
};

// seconds a computer line stays locked per army and kind after it plays (0: every time)
float VoiceGap(std::string_view kind);

bool MutedWhenPaused(std::string_view configName);
float EffectiveVolume(std::string_view configName, float sliderValue, bool paused);

} // namespace KT1::Audio
