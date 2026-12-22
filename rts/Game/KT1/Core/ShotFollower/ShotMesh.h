/* This file is part of the Recoil engine fork of Kardashev Type One (GPL v2 or later). */
// projfx-meshes (docs/parity/audit-projectile-visuals.md): a shot recipe may name a projectile mesh with its own
// scale and view-depth cut-off. When the mesh loads it replaces the slug; past its cut-off nothing of the body
// draws (the original's mesh LODCutoff, map units x 8). A recipe whose mesh is missing keeps the slug.
// Pure: no engine types.
#pragma once

#include <algorithm>
#include <set>
#include <string>

namespace KT1::Core::ShotFollower {
	// least sizes on screen are given in pixels of a view this high, so they look the same on every screen (DESIGN)
	inline constexpr float REFERENCE_VIEW_HEIGHT = 1080.0f;

	// elmos per reference pixel at one elmo from the eye
	inline float ReferencePixel(float tanHalfVerticalFov) { return 2.0f * tanHalfVerticalFov / REFERENCE_VIEW_HEIGHT; }

	struct MeshLook {
		float scale = 1.0f;     // uniform scale of the model
		float cutoff = -1.0f;   // view depth (elmos); <= 0: none
		float length = 0.0f;    // the model's longest side at scale 1 (elmos)
		float minPx = 0.0f;     // least length on screen, reference pixels; <= 0: none
		float maxGrow = 1.0f;   // the most the least length may enlarge the model
	};

	// the mesh's draw scale at a view depth; 0 means do not draw
	inline float MeshScaleAt(const MeshLook& m, float depth) {
		if (!(m.scale > 0.0f)) return 0.0f;
		if (m.cutoff > 0.0f && depth > m.cutoff) return 0.0f;
		return m.scale;
	}

	// the same, enlarged so that a small shot keeps its least length on screen. refPixel: ReferencePixel of the camera
	inline float MeshScaleAt(const MeshLook& m, float depth, float refPixel) {
		const float scale = MeshScaleAt(m, depth);
		const float length = scale * m.length;
		if (!(length > 0.0f) || !(m.minPx > 0.0f) || !(depth > 0.0f)) return scale;
		return scale * std::clamp(m.minPx * refPixel * depth / length, 1.0f, std::max(m.maxGrow, 1.0f));
	}

	// a missing model file is reported once, however many weapons name it
	inline bool FirstReport(std::set<std::string>& reported, const std::string& file) { return reported.insert(file).second; }

	// whether the slug draws: only when no mesh replaced it
	inline bool SlugDraws(bool meshLoaded) { return !meshLoaded; }
}
