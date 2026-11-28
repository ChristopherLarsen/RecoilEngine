/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Veterancy: its columns, declared once for the check, the trace recorder and the replay. No engine include.
// KT1_SCAFFOLD generated from docs/engine/families/COMBAT.spec.json by game-build tools/engine/kt1_scaffold.py.
// Do not edit: change the spec and run the generator again.

#ifndef KT1_SCAFFOLD_VETERANCY_COLUMNS_H
#define KT1_SCAFFOLD_VETERANCY_COLUMNS_H

#include <array>
#include <cstdint>
#include <vector>

namespace KT1::Columns {

// one row: what the system computed for one id (the caller says what the id is: a unit, a call, a step)
struct VeterancyRow {
	static constexpr const char* SYSTEM = "Veterancy";
	static constexpr int COUNT = 3;

	// vet_xp
	float xp{};
	// vet_level
	uint8_t level{};
	// AllowUnitTransfer answer
	bool allow_transfer{};

	// every column once, in the spec's order: visit(name, value, compare)
	template<class R, class V> static void Visit(R& row, V&& visit) {
		visit("xp", row.xp, true);
		visit("level", row.level, true);
		visit("allow_transfer", row.allow_transfer, true);
	}
};

} // namespace KT1::Columns

#endif
