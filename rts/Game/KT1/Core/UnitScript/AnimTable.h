/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 UnitScript: where the running turns, spins and moves of one script stand in its list, by piece and axis, for a clip that asks for
// every joint in a row (CUnitScript::PoseTurn, PoseMove). The list itself stays as it is; the table lives for one clip pose.

#ifndef KT1_CORE_UNIT_SCRIPT_ANIM_TABLE_H
#define KT1_CORE_UNIT_SCRIPT_ANIM_TABLE_H

#include <cstdint>
#include <vector>

namespace KT1::Core::UnitScript {

class AnimTable {
public:
	static constexpr int KINDS = 3, AXES = 3;   // DESIGN: CUnitScript's turn, spin and move, each on three axes
	void Begin(size_t pieces) {
		const size_t slots = pieces * KINDS * AXES;
		if (seen.size() < slots) { seen.resize(slots, 0); at.resize(slots, 0); }
		if (++round == 0) { seen.assign(seen.size(), 0); round = 1; }
	}
	// the first of a kind counts, as in a search from the front; what has no such axis is never asked for
	void Put(int kind, int piece, int axis, int index) {
		if (unsigned(kind) >= KINDS || unsigned(axis) >= AXES) return;
		const size_t slot = Slot(kind, piece, axis);
		if (slot >= seen.size() || seen[slot] == round) return;
		seen[slot] = round;
		at[slot] = index;
	}
	int Find(int kind, int piece, int axis) const {   // -1: none
		const size_t slot = Slot(kind, piece, axis);
		return seen[slot] == round ? at[slot] : -1;
	}

private:
	static size_t Slot(int kind, int piece, int axis) { return (size_t(piece) * KINDS + kind) * AXES + axis; }
	std::vector<uint32_t> seen;
	std::vector<int> at;
	uint32_t round = 0;
};

} // namespace KT1::Core::UnitScript

#endif
