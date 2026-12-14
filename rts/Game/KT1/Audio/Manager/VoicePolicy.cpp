// SPDX-FileCopyrightText: 2026 Christopher Larsen
// SPDX-License-Identifier: GPL-2.0-or-later
// KT1 engine-free
#include "VoicePolicy.h"

namespace KT1::Audio {

bool VoiceThrottle::Shot(int army, bool ready, float now)
{
	auto& state = shots[army];
	const bool fire = ready && !state.wasReady && now - state.last > shotGapSeconds;
	// Even a throttled edge is consumed until readiness drops again.
	state.wasReady = ready;
	if (fire)
		state.last = now;
	return fire;
}

bool VoiceThrottle::Cap(int army, float count, std::optional<float> cap, float now)
{
	if (!cap || *cap < 0)
		return false;

	auto& state = caps[army];
	if (count < *cap) {
		state.armed = true;
		return false;
	}

	if (state.armed && now - state.last >= capGapSeconds) {
		state.armed = false;
		state.last = now;
		return true;
	}
	return false;
}

bool VoiceThrottle::Lock(int army, std::string_view kind, float now)
{
	float gap = 0.0f;   // DESIGN: the lines' repeats; unlisted kinds play every time
	if (kind == "commander_attack")
		gap = 15.5f;
	else if (kind == "unit_cap")
		gap = 10.5f;
	else if (kind == "staging" || kind == "experimental")
		gap = 5.2f;
	else if (kind == "transport_full" || kind == "nuke" || kind == "shot_ready" || kind == "overcharge")
		gap = 1.05f;
	const auto key = std::make_pair(army, std::string(kind));
	const auto found = lines.find(key);
	if (found != lines.end() && now - found->second < gap)
		return false;
	lines[key] = now;
	return true;
}

bool MutedWhenPaused(std::string_view configName)
{
	return configName == "snd_volbattle"
		|| configName == "snd_volgeneral"
		|| configName == "snd_volmusic"
		|| configName == "snd_volunitreply";
}

float EffectiveVolume(std::string_view configName, float sliderValue, bool paused)
{
	return paused && MutedWhenPaused(configName) ? 0 : sliderValue;
}

} // namespace KT1::Audio
