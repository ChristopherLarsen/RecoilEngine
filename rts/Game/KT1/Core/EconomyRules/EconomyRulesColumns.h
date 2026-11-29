/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 EconomyRules: its columns, declared once for the check, the trace recorder and the replay. No engine include.
// KT1_SCAFFOLD generated from docs/engine/families/ECON.spec.json by game-build tools/engine/kt1_scaffold.py.
// Do not edit: change the spec and run the generator again.

#ifndef KT1_SCAFFOLD_ECONOMYRULES_COLUMNS_H
#define KT1_SCAFFOLD_ECONOMYRULES_COLUMNS_H

#include <array>
#include <cstdint>
#include <vector>

namespace KT1::Columns {

// one row: what the system computed for one id (the caller says what the id is: a unit, a call, a step)
struct EconomyRulesRow {
	static constexpr const char* SYSTEM = "EconomyRules";
	static constexpr int COUNT = 8;

	// task.progress
	float upgrade_progress{};
	// task.target
	uint16_t upgrade_target{};
	// energy, mass, upkeep factors
	std::array<float, 3> adjacency{};
	// GG.Tech.Frozen
	bool tech_frozen{};
	// abandoned site progress
	float decay_progress{};
	// button states
	std::vector<float> build_reason{};
	// scout deploy
	uint8_t deploy_state{};
	// the Allow call-ins' answers
	bool allow_answer{};

	// every column once, in the spec's order: visit(name, value, compare)
	template<class R, class V> static void Visit(R& row, V&& visit) {
		visit("upgrade_progress", row.upgrade_progress, true);
		visit("upgrade_target", row.upgrade_target, true);
		visit("adjacency", row.adjacency, true);
		visit("tech_frozen", row.tech_frozen, true);
		visit("decay_progress", row.decay_progress, true);
		visit("build_reason", row.build_reason, true);
		visit("deploy_state", row.deploy_state, true);
		visit("allow_answer", row.allow_answer, true);
	}
};

} // namespace KT1::Columns

#endif
