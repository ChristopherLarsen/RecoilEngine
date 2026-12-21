/* This file is part of the Recoil engine fork of Kardashev Type One (GPL v2 or later). */
// projfx-meshes (docs/parity/audit-projectile-visuals.md): a shot recipe may name a projectile mesh with its own
// scale and view-depth cut-off. When the mesh loads it replaces the slug; past its cut-off nothing of the body
// draws (the original's mesh LODCutoff, map units x 8). A recipe whose mesh is missing keeps the slug.
// Pure: no engine types.
#pragma once

#include <set>
#include <string>

namespace KT1::Core::ShotFollower {
	struct MeshLook {
		float scale = 1.0f;     // uniform scale of the model
		float cutoff = -1.0f;   // view depth (elmos); <= 0: none
	};

	// the mesh's draw scale at a view depth; 0 means do not draw
	inline float MeshScaleAt(const MeshLook& m, float depth) {
		if (!(m.scale > 0.0f)) return 0.0f;
		if (m.cutoff > 0.0f && depth > m.cutoff) return 0.0f;
		return m.scale;
	}

	// a missing model file is reported once, however many weapons name it
	inline bool FirstReport(std::set<std::string>& reported, const std::string& file) { return reported.insert(file).second; }

	// whether the slug draws: only when no mesh replaced it
	inline bool SlugDraws(bool meshLoaded) { return !meshLoaded; }
}
