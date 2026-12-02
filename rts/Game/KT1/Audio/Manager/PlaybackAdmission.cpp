// SPDX-FileCopyrightText: 2026 Christopher Larsen
// SPDX-License-Identifier: GPL-2.0-or-later
#include "PlaybackAdmission.h"

#include <algorithm>
#include <utility>

namespace KT1::Audio {
namespace {

constexpr float TierWindowSeconds = 1.0f; // DESIGN: one-second sound tier window in snd_manager.lua.

} // namespace

RateCheck PlaybackAdmission::CheckRate(std::string_view event, std::optional<std::string_view> unitEvent, PlaybackRate rate, float now) const
{
	if (rate.eventSeconds) {
		const auto previous = lastEvent.find(event);
		if (previous != lastEvent.end() && now - previous->second < *rate.eventSeconds)
			return RateCheck::Event;
	}
	if (unitEvent && rate.unitSeconds) {
		const auto previous = lastUnitEvent.find(*unitEvent);
		if (previous != lastUnitEvent.end() && now - previous->second < *rate.unitSeconds)
			return RateCheck::Unit;
	}
	return RateCheck::Allowed;
}

bool PlaybackAdmission::SpendTier(std::string_view tier, float budgetPerSecond, float density, float now)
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

void PlaybackAdmission::Prune(float now)
{
	active.erase(std::remove_if(active.begin(), active.end(), [now](const auto& voice) {
		return !(voice.expires > now);
	}), active.end());
}

bool PlaybackAdmission::AdmitVoice(std::string_view channel, float maxVoices, float priority, float now)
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

void PlaybackAdmission::RecordPlayed(std::string_view event, std::optional<std::string_view> unitEvent, ActiveVoice voice, float now)
{
	TrackVoice(std::move(voice));
	RecordRates(event, unitEvent, now);
}

void PlaybackAdmission::RecordRates(std::string_view event, std::optional<std::string_view> unitEvent, float now)
{
	lastEvent.insert_or_assign(std::string(event), now);
	if (unitEvent)
		lastUnitEvent.insert_or_assign(std::string(*unitEvent), now);
}

} // namespace KT1::Audio
