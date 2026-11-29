/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 AMove: its columns, declared once for the check, the trace recorder and the replay. No engine include.
// KT1_SCAFFOLD generated from docs/engine/families/ORDERS.spec.json by game-build tools/engine/kt1_scaffold.py.
// Do not edit: change the spec and run the generator again.

#ifndef KT1_SCAFFOLD_AMOVE_COLUMNS_H
#define KT1_SCAFFOLD_AMOVE_COLUMNS_H

#include <array>
#include <cstdint>
#include <vector>

namespace KT1::Columns {

// one row: what the system computed for one id (the caller says what the id is: a unit, a call, a step)
struct AMoveRow {
	static constexpr const char* SYSTEM = "AMove";
	static constexpr int COUNT = 6;

	// amove_state
	uint8_t state{};
	// goal
	std::array<float, 3> goal{};
	// amove_target
	int32_t target{};
	// wheel slot
	int32_t due{};
	// Targeting::SetFocus: the target while the task fights, else none
	int32_t focus{};
	// PICK_DUE, ARRIVED, FRONT_LOST, BUILDER_STEP, in order
	std::vector<float> events{};

	// every column once, in the spec's order: visit(name, value, compare)
	template<class R, class V> static void Visit(R& row, V&& visit) {
		visit("state", row.state, true);
		visit("goal", row.goal, true);
		visit("target", row.target, true);
		visit("due", row.due, true);
		visit("focus", row.focus, true);
		visit("events", row.events, true);
	}
};

} // namespace KT1::Columns

#endif
