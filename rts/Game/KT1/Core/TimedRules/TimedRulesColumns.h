/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 TimedRules: its columns, declared once for the check, the trace recorder and the replay. No engine include.
// KT1_SCAFFOLD generated from docs/engine/families/COMBAT.spec.json by game-build tools/engine/kt1_scaffold.py.
// Do not edit: change the spec and run the generator again.

#ifndef KT1_SCAFFOLD_TIMEDRULES_COLUMNS_H
#define KT1_SCAFFOLD_TIMEDRULES_COLUMNS_H

#include <array>
#include <cstdint>
#include <vector>

namespace KT1::Columns {

// one row: what the system computed for one id (the caller says what the id is: a unit, a call, a step)
struct TimedRulesRow {
	static constexpr const char* SYSTEM = "TimedRules";
	static constexpr int COUNT = 2;

	// per unit and rule
	uint8_t rule_state{};
	// per unit and rule
	int32_t rule_due{};

	// every column once, in the spec's order: visit(name, value, compare)
	template<class R, class V> static void Visit(R& row, V&& visit) {
		visit("rule_state", row.rule_state, true);
		visit("rule_due", row.rule_due, true);
	}
};

} // namespace KT1::Columns

#endif
