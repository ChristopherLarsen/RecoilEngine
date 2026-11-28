/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Damage: its columns, declared once for the check, the trace recorder and the replay. No engine include.
// KT1_SCAFFOLD generated from docs/engine/families/COMBAT.spec.json by game-build tools/engine/kt1_scaffold.py.
// Do not edit: change the spec and run the generator again.

#ifndef KT1_SCAFFOLD_DAMAGE_COLUMNS_H
#define KT1_SCAFFOLD_DAMAGE_COLUMNS_H

#include <array>
#include <cstdint>
#include <vector>

namespace KT1::Columns {

// one row: what the system computed for one id (the caller says what the id is: a unit, a call, a step)
struct DamageRow {
	static constexpr const char* SYSTEM = "Damage";
	static constexpr int COUNT = 5;

	// damage, paralyse, impulse per UnitPreDamaged call
	std::array<float, 3> hit_result{};
	// which rule changed the hit
	uint8_t rule_hit{};
	// damage-over-time entries
	std::vector<float> dot_entries{};
	// death blast parameters
	std::vector<float> blast{};
	// GG.Cmb.lastKill
	int32_t last_kill{};

	// every column once, in the spec's order: visit(name, value, compare)
	template<class R, class V> static void Visit(R& row, V&& visit) {
		visit("hit_result", row.hit_result, true);
		visit("rule_hit", row.rule_hit, true);
		visit("dot_entries", row.dot_entries, true);
		visit("blast", row.blast, true);
		visit("last_kill", row.last_kill, true);
	}
};

} // namespace KT1::Columns

#endif
