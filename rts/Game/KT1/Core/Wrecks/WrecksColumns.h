/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Wrecks: its columns, declared once for the check, the trace recorder and the replay. No engine include.
// KT1_SCAFFOLD generated from docs/engine/families/ECON.spec.json by game-build tools/engine/kt1_scaffold.py.
// Do not edit: change the spec and run the generator again.

#ifndef KT1_SCAFFOLD_WRECKS_COLUMNS_H
#define KT1_SCAFFOLD_WRECKS_COLUMNS_H

#include <array>
#include <cstdint>
#include <vector>

namespace KT1::Columns {

// one row: what the system computed for one id (the caller says what the id is: a unit, a call, a step)
struct WrecksRow {
	static constexpr const char* SYSTEM = "Wrecks";
	static constexpr int COUNT = 5;

	// pending.at
	int32_t pending_step{};
	// mass, energy, health decided
	std::array<float, 3> wreck_value{};
	// the feature made for a unit
	int32_t wreck_feature{};
	// why no wreck
	uint8_t wreck_none{};
	// feature resources after damage
	std::vector<float> wreck_resources{};

	// every column once, in the spec's order: visit(name, value, compare)
	template<class R, class V> static void Visit(R& row, V&& visit) {
		visit("pending_step", row.pending_step, true);
		visit("wreck_value", row.wreck_value, true);
		visit("wreck_feature", row.wreck_feature, true);
		visit("wreck_none", row.wreck_none, true);
		visit("wreck_resources", row.wreck_resources, true);
	}
};

} // namespace KT1::Columns

#endif
