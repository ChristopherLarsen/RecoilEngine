// SPDX-FileCopyrightText: 2026 Christopher Larsen
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace KT1::Audio {

enum class RateCheck { Allowed, Event, Unit };

struct PlaybackRate {
	std::optional<float> eventSeconds;
	std::optional<float> unitSeconds;
};

struct ActiveVoice {
	std::string channel;
	std::string item;
	float priority;
	float expires;
};

class PlaybackAdmission {
public:
	RateCheck CheckRate(std::string_view event, std::optional<std::string_view> unitEvent, PlaybackRate rate, float now) const;
	// The tier budget is consumed before the voice limit and the physical play attempt.
	bool SpendTier(std::string_view tier, float budgetPerSecond, float density, float now);
	bool AdmitVoice(std::string_view channel, float maxVoices, float priority, float now);
	void Prune(float now);
	// Ambience tracks its scheduled voices without recording rate history.
	void TrackVoice(ActiveVoice voice);
	// An engine refusal must leave the rate history unchanged. Only successful handoffs are recorded.
	void RecordPlayed(std::string_view event, std::optional<std::string_view> unitEvent, ActiveVoice voice, float now);
	void RecordRates(std::string_view event, std::optional<std::string_view> unitEvent, float now);

	const std::vector<ActiveVoice>& Active() const { return active; }

private:
	struct TierWindow {
		float start;
		float count = 0;
	};

	std::map<std::string, float, std::less<>> lastEvent;
	std::map<std::string, float, std::less<>> lastUnitEvent;
	std::map<std::string, TierWindow, std::less<>> tierWindows;
	std::vector<ActiveVoice> active;
};

} // namespace KT1::Audio
