// SPDX-FileCopyrightText: 2026 Christopher Larsen
// SPDX-License-Identifier: GPL-2.0-or-later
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
