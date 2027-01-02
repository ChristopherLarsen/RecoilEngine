/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 UnitAnim core: the hatches over a weapon's tubes. One clip ("Hatch") opens them all; each hatch has its own place in it, so that
// only the one over the next tube moves. Drawing only: no shot waits for a hatch. No engine include: the adapter
// (Rules/UnitScript/UnitScriptHatches.cpp) says what the weapons do and moves the pieces.
//
// PARITY: units/UES0304/UES0304_script.lua: the hatch of the current rack turns 90 degrees at 90 a second while the muzzle charges for its
// second, stays a second more for the missile to clear it, and turns back at the same speed.
// PARITY: units/URS0304/URS0304_unit.bp names no MuzzleChargeDelay: that submarine's cruise missile does not wait, a loaded tube fires in the
// step that it gets its target. So a hatch that nothing announced stands open in the step of the shot, and the shot stays as it is.

#ifndef KT1_CORE_UNITANIM_HATCHES_H
#define KT1_CORE_UNITANIM_HATCHES_H

#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <sstream>
#include <string>
#include <vector>

#include "Game/KT1/Core/UnitAnim/LayerClips.h"

namespace KT1::Core::UnitAnim::Hatches {

constexpr const char* NAME = "Hatch";
constexpr float CLEAR_S = 1.0f;   // PARITY: UES0304_script.lua WaitSeconds(1)

struct Rig {
	ClipPlayer::Clip clip;
	std::vector<int> doors;                 // the piece of each hatch
	std::vector<std::vector<int>> tubes;    // by weapon, by tube: the hatch over it
	bool Active() const { return !doors.empty(); }
	int Over(int weapon, int tube) const {  // -1: none
		if (weapon < 0 || tube < 0 || weapon >= static_cast<int>(tubes.size()) || tubes[weapon].empty()) return -1;
		return tubes[weapon][tube % tubes[weapon].size()];
	}
};

// The model descriptor's hatches=<weapon>:<piece>:<piece>...,<weapon>:...: the weapon counted from 1, one piece a tube in the order they fire. A
// name the model or the clip lacks is no hatch, and one over two tubes, or two weapons', is the same hatch.
template<class PieceOf>
void Read(Rig& rig, const std::string& text, size_t weapons, PieceOf&& pieceOf) {
	rig.tubes.resize(weapons);
	std::istringstream all(text);
	for (std::string entry; std::getline(all, entry, ','); ) {
		std::istringstream list(entry);
		std::string word;
		std::getline(list, word, ':');
		const int weapon = std::atoi(word.c_str()) - 1;
		if (weapon < 0 || weapon >= static_cast<int>(weapons)) continue;
		std::vector<int>& out = rig.tubes[weapon];
		out.clear();
		while (std::getline(list, word, ':')) {
			const int piece = pieceOf(word);
			const bool moves = piece >= 0 && std::any_of(rig.clip.tracks.begin(), rig.clip.tracks.end(), [&](const ClipPlayer::Track& t) { return t.piece == piece; });
			if (!moves) { out.push_back(-1); continue; }
			const auto at = std::find(rig.doors.begin(), rig.doors.end(), piece);
			out.push_back(static_cast<int>(at - rig.doors.begin()));
			if (at == rig.doors.end()) rig.doors.push_back(piece);
		}
	}
}

struct Hatch { float time = 0, clear = 0; };   // clip seconds; seconds it still stays open for what has left. Saved
constexpr int32_t MAX_HATCHES = 256;           // DESIGN: more than any model has; a longer list is a broken save
template<class A> void Walk(A& a, std::vector<Hatch>& hatches) {
	int32_t n = static_cast<int32_t>(hatches.size());
	a.I(n);
	hatches.resize(n < 0 || n > MAX_HATCHES ? 0 : n);
	for (Hatch& h : hatches) { a.F(h.time); a.F(h.clear); }
}

// a shot leaves its tube now: whatever its hatch was doing, it is open. True: it moved
inline bool Left(Hatch& h, float seconds) {
	const bool moved = h.time != seconds;
	h = {seconds, CLEAR_S};
	return moved;
}
// `due`: a shot leaves its tube within the clip's length. False: it did not move
inline bool Step(Hatch& h, float seconds, float step, bool due) {
	const float before = h.time;
	const bool left = h.clear > 0.0f;
	h.time = LayerClips::Toward(h.time, seconds, step, due || left);
	h.clear = std::max(0.0f, h.clear - step);
	return h.time != before;
}

} // namespace KT1::Core::UnitAnim::Hatches

#endif
