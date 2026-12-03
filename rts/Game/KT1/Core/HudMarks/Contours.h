/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// The terrain lines (UI-SPEC 6.7, 5.10): the levels between the lowest and highest ground, and marching squares over a height grid.
// No engine include.

#ifndef KT1_CORE_HUD_MARKS_CONTOURS_H
#define KT1_CORE_HUD_MARKS_CONTOURS_H

#include <algorithm>
#include <vector>

namespace KT1::Core::HudMarks {

struct Level { float height = 0; bool shore = false; };
struct Segment { float x1 = 0, z1 = 0, x2 = 0, z2 = 0; };

// a level at the water when there is water, and six spaced evenly above it on ground that rises more than 20 elmos
inline std::vector<Level> LevelsOf(float low, float high) {
	constexpr int CONTOURS = 6;            // PLACEHOLDER
	constexpr float LEAST = 20.0f;         // DESIGN: elmos
	std::vector<Level> out;
	if (low < 0.0f) out.push_back({0.0f, true});
	const float base = std::max(low, 0.0f);
	if (high - base <= LEAST) return out;
	for (int i = 1; i <= CONTOURS; ++i) out.push_back({base + (high - base) * static_cast<float>(i) / (CONTOURS + 1), false});
	return out;
}

struct Grid { int nx = 0, nz = 0; float step = 0; std::vector<float> heights; float At(int i, int j) const { return heights[j * (nx + 1) + i]; } };   // nx by nz cells

inline std::vector<Segment> Trace(const Grid& g, float level) {
	struct Point { float x, z, h; };
	std::vector<Segment> out;
	for (int i = 0; i < g.nx; ++i) {
		for (int j = 0; j < g.nz; ++j) {
			const float x0 = static_cast<float>(i) * g.step, z0 = static_cast<float>(j) * g.step, x1 = x0 + g.step, z1 = z0 + g.step;
			const Point c[] = {{x0, z0, g.At(i, j)}, {x1, z0, g.At(i + 1, j)}, {x1, z1, g.At(i + 1, j + 1)}, {x0, z1, g.At(i, j + 1)}};
			Point found[std::size(c)];
			size_t n = 0;
			for (size_t k = 0; k < std::size(c); ++k) {
				const auto& a = c[k];
				const auto& b = c[(k + 1) % std::size(c)];
				if ((a.h < level) == (b.h < level)) continue;
				const float t = (level - a.h) / (b.h - a.h);
				found[n++] = {a.x + (b.x - a.x) * t, a.z + (b.z - a.z) * t, level};
			}
			for (size_t k = 0; k + 1 < n; k += 2) out.push_back({found[k].x, found[k].z, found[k + 1].x, found[k + 1].z});
		}
	}
	return out;
}

} // namespace KT1::Core::HudMarks

#endif
