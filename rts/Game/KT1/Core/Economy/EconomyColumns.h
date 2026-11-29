/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Economy: its columns, declared once for the check, the trace recorder and the replay. No engine include.
// KT1_SCAFFOLD generated from docs/engine/families/ECON.spec.json by game-build tools/engine/kt1_scaffold.py.
// Do not edit: change the spec and run the generator again.

#ifndef KT1_SCAFFOLD_ECONOMY_COLUMNS_H
#define KT1_SCAFFOLD_ECONOMY_COLUMNS_H

#include <array>
#include <cstdint>
#include <vector>

namespace KT1::Columns {

// one row: what the system computed for one id (the caller says what the id is: a unit, a call, a step)
struct EconomyRow {
	static constexpr const char* SYSTEM = "Economy";
	static constexpr int COUNT = 20;

	// t.im per settle
	float income_m{};
	// t.ie per settle
	float income_e{};
	// t.qm
	float request_m{};
	// t.qe
	float request_e{};
	// t.sharem
	float share_m{};
	// t.sharee
	float share_e{};
	// t.dm
	float drawn_m{};
	// t.de
	float drawn_e{};
	// metal store written
	float stored_m{};
	// energy store written
	float stored_e{};
	// GG.Eco.overflowGiven
	std::vector<float> overflow_given{};
	// power.frac
	float power_frac{};
	// power.rfrac
	float power_rfrac{};
	// power.scale
	float field_scale{};
	// the grants in list order: request handle, share
	std::vector<float> grants{};
	// upkeep.on
	bool upkeep_on{};
	// upkeep.share
	float upkeep_share{};
	// upkeep.restartAt
	int32_t restart_step{};
	// sensor radii written
	std::vector<float> field_range{};
	// unit and team rules params written
	std::vector<float> rules_written{};

	// every column once, in the spec's order: visit(name, value, compare)
	template<class R, class V> static void Visit(R& row, V&& visit) {
		visit("income_m", row.income_m, true);
		visit("income_e", row.income_e, true);
		visit("request_m", row.request_m, true);
		visit("request_e", row.request_e, true);
		visit("share_m", row.share_m, true);
		visit("share_e", row.share_e, true);
		visit("drawn_m", row.drawn_m, true);
		visit("drawn_e", row.drawn_e, true);
		visit("stored_m", row.stored_m, true);
		visit("stored_e", row.stored_e, true);
		visit("overflow_given", row.overflow_given, true);
		visit("power_frac", row.power_frac, true);
		visit("power_rfrac", row.power_rfrac, true);
		visit("field_scale", row.field_scale, true);
		visit("grants", row.grants, true);
		visit("upkeep_on", row.upkeep_on, true);
		visit("upkeep_share", row.upkeep_share, true);
		visit("restart_step", row.restart_step, true);
		visit("field_range", row.field_range, true);
		visit("rules_written", row.rules_written, true);
	}
};

} // namespace KT1::Columns

#endif
