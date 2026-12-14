/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 sound cues (port 23-001, 23-007): the ability cue names and their edges, engine-free (KT1 engine-free).
// The rules raise these through Cues::Raise; the names are the events of game/sounds/manifest.json.
#pragma once

#include "Game/KT1/Core/Cues/CueState.h"

namespace KT1::Core::Cues {

// the looping event of an ambient lane (KT1SoundManager::LaneLoops plays the same names); nullptr for none
constexpr const char* LaneLoopEvent(Lane lane) {
	switch (lane) {
		case Lane::Active: return "active_loop";
		case Lane::Build: return "build_loop";
		case Lane::Capture: return "capture_loop";
		case Lane::Reclaim: return "reclaim_loop";
		case Lane::Enhance: return "enhance_loop";
		case Lane::Teleport: return "teleport_loop";
		case Lane::Beam: return "beam_loop";
		default: return nullptr;
	}
}

// the fuel rule's event codes (1 empty, 2 fuel again after empty, 3 low): the cue once per edge.
// Low repeats every step while low, so it cues only when the fuel before the step was not low.
constexpr const char* FuelCue(int kind, bool wasLow) {
	if (kind == 1) return "fuel_empty";
	if (kind == 2) return "refuel";
	if (kind == 3 && !wasLow) return "fuel_low";
	return nullptr;
}

// a toggle flip of the jamming cap: on/off once per change, none when it did not change
constexpr const char* JamCue(bool before, bool after) {
	if (before == after) return nullptr;
	return after ? "jam_on" : "jam_off";
}

// a silo launch that spent a missile
constexpr const char* LaunchCue(bool strategic) { return strategic ? "launch_strategic" : "launch_tactical"; }

} // namespace KT1::Core::Cues
