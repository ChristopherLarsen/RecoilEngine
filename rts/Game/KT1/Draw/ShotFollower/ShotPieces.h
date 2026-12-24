// This file is part of the Spring engine (GPL v2 or later), see LICENSE.html

#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

// Which shots are pieces of a burst shell, so that they wear their weapon's ".frag" row (PARITY: the original's pieces are another
// projectile with trail emitters of its own, TIFFragmentationSensorShell02_script.lua). Look only: never saved, never read by the sim.
namespace KT1::Shots {
class PieceMarks {
public:
	void Made(int32_t id) {                          // by the sim, as the piece is made
		if (id < 0) return;
		Grow(id);
		made[id] = 1;
	}
	// at each sight of a shot: whether the shot of this id is a piece; `fresh`: the id was not in the step before
	bool Take(int32_t id, bool fresh) {
		if (id < 0) return false;
		Grow(id);
		if (made[id] != 0) { made[id] = 0; live[id] = 1; }
		else if (fresh) live[id] = 0;                 // a reused id
		return live[id] != 0;
	}
	// a new match, whose ids start again: no mark of the last one's shots stays
	void Clear() {
		made.clear();
		live.clear();
	}
private:
	void Grow(int32_t id) {
		if (static_cast<size_t>(id) < made.size()) return;
		made.resize(id + 1, 0);
		live.resize(id + 1, 0);
	}
	std::vector<uint8_t> made, live;
};
inline PieceMarks pieceMarks;
}
