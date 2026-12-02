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
	std::optional<double> eventSeconds;
	std::optional<double> unitSeconds;
};

struct ActiveVoice {
	std::string channel;
	std::string item;
	double priority;
	double expires;
};

class PlaybackAdmission {
public:
	RateCheck CheckRate(std::string_view event, std::optional<int> unit, PlaybackRate rate, double now) const;
	// The tier budget is consumed before the voice limit and the physical play attempt.
	bool SpendTier(std::string_view tier, double budgetPerSecond, double density, double now);
	bool AdmitVoice(std::string_view channel, double maxVoices, double priority, double now);
	void Prune(double now);
	// Ambience tracks its scheduled voices without recording rate history.
	void TrackVoice(ActiveVoice voice);
	// An engine refusal must leave the rate history unchanged. Only successful handoffs are recorded.
	void RecordPlayed(std::string_view event, std::optional<int> unit, ActiveVoice voice, double now);

	const std::vector<ActiveVoice>& Active() const { return active; }

private:
	struct TierWindow {
		double start;
		double count = 0;
	};

	std::map<std::string, double, std::less<>> lastEvent;
	std::map<std::string, double, std::less<>> lastUnitEvent;
	std::map<std::string, TierWindow, std::less<>> tierWindows;
	std::vector<ActiveVoice> active;
};

} // namespace KT1::Audio
