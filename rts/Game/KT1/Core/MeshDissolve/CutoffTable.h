/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Core: the view width at which each unit's model is gone, by the community-patched original's size rule. Engine-free.
// Values: game-build game/data/kt1/modelcutoff.json, written by tools/data/model_cutoffs.py. A unit with no row, and a build
// without the file, keep the def's own model_cutoff_zoom.
#ifndef KT1_CORE_MESHDISSOLVE_CUTOFFTABLE_H
#define KT1_CORE_MESHDISSOLVE_CUTOFFTABLE_H

#include <string>
#include <string_view>
#include <vector>

namespace KT1::Core::MeshDissolve {

struct CutoffTable {
	struct Row {
		std::string unit;     // customParams.eco_code
		float goneAt = 0.0f;  // map units of view width; 0: no value
	};
	std::vector<Row> units;

	template <class Schema> void Describe(Schema& s) {   // Data/Schema.h
		s.List("units", units, [](Schema& r, Row& row) {
			r.Field("unit", row.unit);
			r.Field("gone_at", row.goneAt);
		});
	}

	// 0: no row. Asked once per def, so a plain walk.
	float GoneAt(std::string_view unit) const {
		for (const Row& row: units)
			if (row.unit == unit) return row.goneAt;
		return 0.0f;
	}
};

// table: GoneAt, 0 for none; own: the def's model_cutoff_zoom, 0 for none; bySize: CutoffForSize
inline float PickCutoff(bool useTable, float table, float own, float bySize) {
	if (useTable && table > 0.0f) return table;
	return own > 0.0f ? own : bySize;
}

} // namespace KT1::Core::MeshDissolve

#endif
