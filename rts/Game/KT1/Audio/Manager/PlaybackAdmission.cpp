// SPDX-FileCopyrightText: 2026 Christopher Larsen
// SPDX-License-Identifier: GPL-2.0-or-later
#include "PlaybackAdmission.h"

#include <algorithm>
#include <utility>

namespace KT1::Audio {
namespace {

constexpr double TierWindowSeconds = 1.0; // DESIGN: one-second sound tier window in snd_manager.lua.

std::string UnitEvent(std::string_view event, int unit)
{
	return std::string(event) + std::to_string(unit);
}

} // namespace

RateCheck PlaybackAdmission::CheckRate(std::string_view event, std::optional<int> unit, PlaybackRate rate, double now) const
{
	if (rate.eventSeconds) {
		const auto previous = lastEvent.find(event);
		if (previous != lastEvent.end() && now - previous->second < *rate.eventSeconds)
			return RateCheck::Event;
	}
	if (unit && rate.unitSeconds) {
		const auto previous = lastUnitEvent.find(UnitEvent(event, *unit));
		if (previous != lastUnitEvent.end() && now - previous->second < *rate.unitSeconds)
			return RateCheck::Unit;
	}
	return RateCheck::Allowed;
}

bool PlaybackAdmission::SpendTier(std::string_view tier, double budgetPerSecond, double density, double now)
{
	if (!(budgetPerSecond > 0))
		return true;
	auto& window = tierWindows.try_emplace(std::string(tier), TierWindow{now}).first->second;
	if (now - window.start >= TierWindowSeconds)
		window = {now};
	if (window.count >= budgetPerSecond * density)
		return false;
	++window.count;
	return true;
}

void PlaybackAdmission::Prune(double now)
{
	active.erase(std::remove_if(active.begin(), active.end(), [now](const auto& voice) {
		return !(voice.expires > now);
	}), active.end());
}

bool PlaybackAdmission::AdmitVoice(std::string_view channel, double maxVoices, double priority, double now)
{
	Prune(now);
	std::size_t count = 0;
	auto lowest = active.end();
	for (auto voice = active.begin(); voice != active.end(); ++voice) {
		if (voice->channel != channel)
			continue;
		++count;
		if (lowest == active.end() || voice->priority < lowest->priority)
			lowest = voice;
	}
	if (!(count >= maxVoices))
		return true;
	if (lowest == active.end() || !(priority > lowest->priority))
		return false;
	active.erase(lowest);
	return true;
}

void PlaybackAdmission::TrackVoice(ActiveVoice voice)
{
	active.push_back(std::move(voice));
}

void PlaybackAdmission::RecordPlayed(std::string_view event, std::optional<int> unit, ActiveVoice voice, double now)
{
	TrackVoice(std::move(voice));
	lastEvent.insert_or_assign(std::string(event), now);
	if (unit)
		lastUnitEvent.insert_or_assign(UnitEvent(event, *unit), now);
}

} // namespace KT1::Audio
