/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Formations core: a group sets off row by row (parity row MO2b). No engine include.
//
// PARITY:faf-re ai/CAiPathNavigator.cpp:1306-1324, 1618-1624, ai/CAiFormationInstance.cpp:3646-3670 and formations.lua:845-860 (the
// original's data archive): a unit that begins an order of a group waits ten ticks of 0.1 s for each row it is behind the front one
// before it asks for its way. Until then a standing unit stands, and one under way drives on along its old way. So does every order
// that lays a formation, a plain click too, and again at each of its queued points. Aircraft have no rows.
// Different: the front row's own one tick (0.1 s) is left out.

#ifndef KT1_CORE_FORMATIONS_ROW_START_H
#define KT1_CORE_FORMATIONS_ROW_START_H

#include <cstdint>

namespace KT1::Core::Formations {

// the rows' time a unit in this row of its block (0: the front) waits; a block of ships or submarines counts one and a half a row
constexpr int32_t StartRow(int32_t row, bool water) {
	constexpr int32_t LINE_BREAK_PARTS = 2;   // PARITY:formations.lua:403-570 LineBreak 0.5; the whole part counts
	if (row <= 0) return 0;
	return water ? row + row / LINE_BREAK_PARTS : row;
}

struct RowStart {                  // one unit's wait for its row's turn, for one order
	int32_t row = 0;               // StartRow
	bool begun = false;            // the unit is on this order
	bool over = false;             // its turn has come
	int32_t at = 0;                // the frame it comes, once begun
	template<class A> void Walk(A& a) { a(row, begun, over, at); }

	bool Waits() const { return row > 0 && !over; }
	// a frame in which the unit is on this order; true once: its row's turn. `second`: a second in frames
	bool Step(int32_t frame, int32_t second) {
		if (!Waits()) return false;
		if (!begun) at = frame + row * second;
		begun = true;
		over = frame >= at;
		return over;
	}
	void Again() { begun = over = false; }   // the same order comes round again (a patrol's leg)
};

} // namespace KT1::Core::Formations

#endif
