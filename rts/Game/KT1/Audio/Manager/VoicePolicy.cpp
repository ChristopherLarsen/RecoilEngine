// SPDX-FileCopyrightText: 2026 Christopher Larsen
// SPDX-License-Identifier: GPL-2.0-or-later
// KT1 engine-free
#include "VoicePolicy.h"

namespace KT1::Audio {

bool VoiceThrottle::Shot(int army, int unit, bool ready, float now)
{
	auto& state = shots[army];
	const bool fire = unit >= 0 && unit == state.unit && ready && !state.wasReady && now - state.last > shotGapSeconds;
	// Even a throttled edge is consumed until readiness drops again.
	state.unit = unit;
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
	// The commander, air pad and refused-transfer lines are not here: their HUD rows hold the lock (Core/HudAlerts/Alerts.h SimPaced).
	if (kind == "experimental")
		return 5.2f;    // DESIGN
	if (kind == "transport_full" || kind == "nuke" || kind == "shot_ready" || kind == "overcharge")
		return 1.05f;   // PARITY: lua/aibrain.lua VOSounds OnTransportFull / NuclearLaunchDetected timeout 1 s (shot: lua/ui/game/orders.lua:1042); DESIGN +0.05 s
	if (kind == "mass_low" || kind == "energy_low" || kind == "mass_critical" || kind == "energy_critical" || kind == "storage_full")
		return 10.5f;   // DESIGN: extras, heard only with the extravoices option (ui-scan UI25: nothing in the original plays its economy
		                // lines); spaced as its refused-transfer line, +0.5 s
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
