/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Placement: its columns, declared once for the check, the trace recorder and the replay. No engine include.
// KT1_SCAFFOLD generated from docs/engine/families/ECON.spec.json by game-build tools/engine/kt1_scaffold.py.
// Do not edit: change the spec and run the generator again.

#ifndef KT1_SCAFFOLD_PLACEMENT_COLUMNS_H
#define KT1_SCAFFOLD_PLACEMENT_COLUMNS_H

#include <array>
#include <cstdint>
#include <vector>

namespace KT1::Columns {

// one row: what the system computed for one id (the caller says what the id is: a unit, a call, a step)
struct PlacementRow {
	static constexpr const char* SYSTEM = "Placement";
	static constexpr int COUNT = 5;

	// the Allow call-ins' answers
	bool allow_answer{};
	// build_refused reason
	uint8_t refusal{};
	// units moved off a site
	std::vector<float> move_goal{};
	// features destroyed
	std::vector<int32_t> cleared_props{};
	// GG.Placement.watched
	std::vector<float> watched_site{};

	// every column once, in the spec's order: visit(name, value, compare)
	template<class R, class V> static void Visit(R& row, V&& visit) {
		visit("allow_answer", row.allow_answer, true);
		visit("refusal", row.refusal, true);
		visit("move_goal", row.move_goal, true);
		visit("cleared_props", row.cleared_props, true);
		visit("watched_site", row.watched_site, true);
	}
};

} // namespace KT1::Columns

#endif
