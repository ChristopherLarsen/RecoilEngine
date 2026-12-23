// SPDX-FileCopyrightText: 2026 Christopher Larsen
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <optional>

namespace KT1::Audio {

// Whose result is heard, and when. PARITY (gameresult.lua 28-53): my army's result sounds once, the moment it is known: a win, or
// the lost sound for anything else. Here a beaten player is made an observer at once, so a defeat is seen as "I watch now and the
// army I played is gone", not at the match's end. Engine-free.
class MatchResult {
public:
	enum class Sound { None, Victory, Defeat };

	// each update; dead: is that army out of the match
	template<class Dead>
	Sound Step(bool watching, int myArmy, Dead&& dead) {
		if (!watching) {
			army = myArmy;
			return Sound::None;
		}
		return army && dead(*army) ? Tell(Sound::Defeat) : Sound::None;
	}
	// the match is over; one who watches has heard, or will at the next step, or never played
	Sound Over(bool watching, bool won) { return watching ? Sound::None : Tell(won ? Sound::Victory : Sound::Defeat); }

private:
	Sound Tell(Sound s) {
		if (told) return Sound::None;
		told = true;
		return s;
	}

	std::optional<int> army;   // the one I last played; nothing: I only ever watched
	bool told = false;
};

} // namespace KT1::Audio
