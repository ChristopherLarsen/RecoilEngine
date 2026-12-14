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

float VoiceGap(std::string_view kind)
{
	// The original locks each voice key per army while a thread waits out its timeout, then clears it
	// (lua/aibrain.lua VOSounds + PlayVOSoundThread). We add a margin so a repeat on the boundary waits for the next one.
	if (kind == "commander_attack")
		return 15.5f;   // PARITY: lua/aibrain.lua VOSounds OnPlayCommanderUnderAttackVO timeout 15 s; DESIGN +0.5 s margin
	if (kind == "unit_cap" || kind == "transfer_failed")
		return 10.5f;   // PARITY: lua/aibrain.lua VOSounds OnFailedUnitTransfer (the unit-cap line) timeout 10 s; DESIGN +0.5 s
	if (kind == "staging" || kind == "experimental")
		return 5.2f;    // PARITY: lua/aibrain.lua VOSounds staging-platform lines timeout 5 s; DESIGN +0.2 s
	if (kind == "transport_full" || kind == "nuke" || kind == "shot_ready" || kind == "overcharge")
		return 1.05f;   // PARITY: lua/aibrain.lua VOSounds OnTransportFull / NuclearLaunchDetected timeout 1 s; DESIGN +0.05 s
	if (kind == "mass_low" || kind == "energy_low" || kind == "mass_critical" || kind == "energy_critical" || kind == "storage_full")
		return 10.5f;   // DESIGN: the original's economy lines are engine-side with no timeout in its Lua; same as the unit-cap line
	if (kind == "base_attack")
		return 15.5f;   // DESIGN: as the commander line, so a long siege does not repeat it
	return 0.0f;        // DESIGN: unlisted kinds play every time (the HUD alert rows already merge repeats)
}

bool VoiceThrottle::Lock(int army, std::string_view kind, float now)
{
	const float gap = VoiceGap(kind);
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
