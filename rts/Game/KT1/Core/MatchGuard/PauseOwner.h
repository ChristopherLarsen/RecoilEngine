/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 MatchGuard, engine-free: who holds the pause, so a pause ends when that player leaves (recheck 01-019).

#ifndef KT1_MATCH_GUARD_PAUSE_OWNER_H
#define KT1_MATCH_GUARD_PAUSE_OWNER_H

#include <cstdint>

namespace KT1::Core::MatchGuard {

// PARITY: the original resumes the sim when the command source that paused it terminates; anyone may still unpause by hand
struct PauseOwner {
	static constexpr int32_t NONE = -1;
	int32_t by = NONE;   // the player whose pause holds; NONE while running

	void Set(int32_t player, bool paused) { by = paused ? player : NONE; }
	// PARITY: the original's pause.lua SessionResume: in a multiplayer match only the player who paused may resume at
	// once; anyone else waits until the pause has lasted ResumeAfter seconds. Replays and solo play resume freely.
	static constexpr double ResumeAfter = 10.0;
	double since = 0.0;   // when the holding pause began, in seconds on the caller's clock

	// PARITY (UI8b): an observer in a match with anyone else waits too, also when one player is left; alone it is free
	static bool Shared(int humans, int present, bool spectator) { return humans > 1 || (spectator && present > 1); }

	bool MayResume(int32_t player, double now, bool multiplayer) const {
		return !multiplayer || by == NONE || by == player || now - since > ResumeAfter;
	}

	// 15-061, 15-062: only the first pause request takes ownership and spends
	// a timeout. A demo instead uses every request as a playback toggle.
	bool Request(int32_t player, bool& paused, bool requested, bool demo, double now = 0.0, bool multiplayer = false) {
		if (!demo && paused == requested) return false;
		if (!demo && paused && !requested && !MayResume(player, now, multiplayer)) return false;
		paused = demo ? !paused : requested;
		Set(player, paused);
		since = now;
		return true;
	}

	// player left: true when the game must resume (it held the pause); the pause is then cleared
	bool Left(int32_t player) {
		if (by == NONE || by != player) return false;
		by = NONE;
		return true;
	}
};

} // namespace KT1::Core::MatchGuard

#endif
