/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 BuildSteps: its columns, declared once for the check, the trace recorder and the replay. No engine include.
// KT1_SCAFFOLD generated from docs/engine/families/ECON.spec.json by game-build tools/engine/kt1_scaffold.py.
// Do not edit: change the spec and run the generator again.

#ifndef KT1_SCAFFOLD_BUILDSTEPS_COLUMNS_H
#define KT1_SCAFFOLD_BUILDSTEPS_COLUMNS_H

#include <array>
#include <cstdint>
#include <vector>

namespace KT1::Columns {

// one row: what the system computed for one id (the caller says what the id is: a unit, a call, a step)
struct BuildStepsRow {
	static constexpr const char* SYSTEM = "BuildSteps";
	static constexpr int COUNT = 14;

	// the builder's target
	int32_t work_target{};
	// work.since
	int32_t work_since{};
	// progress requested this settle
	float work_part{};
	// hold_reason
	uint8_t hold_reason{};
	// work_pct
	uint8_t work_pct{};
	// build progress written
	float build_progress{};
	// health written
	float health{};
	// spent[target]
	std::vector<float> paid{};
	// captureProgress
	float capture_progress{};
	// captureTeam
	uint8_t capture_team{};
	// captured events
	std::vector<float> captured{};
	// feature resources written
	std::vector<float> reclaim_left{};
	// rolloffUntil
	int32_t rolloff_step{};
	// the Allow call-ins' answers
	bool allow_answer{};

	// every column once, in the spec's order: visit(name, value, compare)
	template<class R, class V> static void Visit(R& row, V&& visit) {
		visit("work_target", row.work_target, true);
		visit("work_since", row.work_since, true);
		visit("work_part", row.work_part, true);
		visit("hold_reason", row.hold_reason, true);
		visit("work_pct", row.work_pct, true);
		visit("build_progress", row.build_progress, true);
		visit("health", row.health, true);
		visit("paid", row.paid, true);
		visit("capture_progress", row.capture_progress, true);
		visit("capture_team", row.capture_team, true);
		visit("captured", row.captured, true);
		visit("reclaim_left", row.reclaim_left, true);
		visit("rolloff_step", row.rolloff_step, true);
		visit("allow_answer", row.allow_answer, true);
	}
};

} // namespace KT1::Columns

#endif
