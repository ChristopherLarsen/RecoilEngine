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
	// 15-061, 15-062: only the first pause request takes ownership and spends
	// a timeout. A demo instead uses every request as a playback toggle.
	bool Request(int32_t player, bool& paused, bool requested, bool demo) {
		if (!demo && paused == requested) return false;
		paused = demo ? !paused : requested;
		Set(player, paused);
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
