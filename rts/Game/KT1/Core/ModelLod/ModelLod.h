/* This file is part of the Recoil engine fork of Kardashev Type One (GPL v2 or later). */
// PARITY (shlod-lod-meshes, docs/parity/audit-unit-shadows-lod.md): the original gives each model a LOD mesh chain
// (blueprint Display.Mesh.LODs, one LODCutoff per mesh, map units) used by both the draw and the shadow pass. Mesh i
// is drawn while the view distance is below LODCutoff[i]; past the last cutoff the model is gone (our model cutoff
// and dissolve handle that). Most common chains in the original: 100/215 (small units), 120/300, 200/500, 120/215.
// Pure: no engine types.
#pragma once

#include <cstdlib>
#include <string>
#include <vector>

namespace KT1::Core::ModelLod {
	// the mesh index for a view distance: the first mesh whose cutoff the distance is below; past them all, the last
	// mesh (the cutoff/dissolve hides it). Cutoffs ascending; an empty chain is mesh 0.
	inline int Pick(float distance, const float* cutoffs, int numCutoffs) {
		int i = 0;
		while (i < numCutoffs - 1 && distance >= cutoffs[i]) ++i;
		return i;
	}

	// "a|b|c" into its non-empty parts
	inline std::vector<std::string> SplitList(const std::string& s) {
		std::vector<std::string> out;
		size_t start = 0;
		while (start <= s.size()) {
			const size_t bar = s.find('|', start);
			const size_t end = (bar == std::string::npos) ? s.size() : bar;
			if (end > start) out.emplace_back(s.substr(start, end - start));
			if (bar == std::string::npos) break;
			start = bar + 1;
		}
		return out;
	}

	// "100|215" into cutoffs; empty if any part is not a positive number or the list is not ascending
	inline std::vector<float> ParseCutoffs(const std::string& s) {
		std::vector<float> out;
		for (const std::string& part: SplitList(s)) {
			char* end = nullptr;
			const float v = std::strtof(part.c_str(), &end);
			if (end == part.c_str() || *end != '\0' || !(v > 0.0f) || (!out.empty() && v <= out.back())) return {};
			out.push_back(v);
		}
		return out;
	}
}
