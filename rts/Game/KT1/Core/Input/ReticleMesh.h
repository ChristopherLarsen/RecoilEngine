/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 input core, engine-free: the selection markers of a picture as one strip of points (KT1InputReticle.cpp, KT1ReticleBatch). The same
// points, colours and order as drawing each band by itself: with 400 marked units those were 25,600 strips, a call to the driver a point,
// and the ground's height was read twice at each place.

#ifndef KT1_CORE_INPUT_RETICLE_MESH_H
#define KT1_CORE_INPUT_RETICLE_MESH_H

#include "Cursor.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

namespace KT1::Core::Input {

inline constexpr bool RETICLE_BATCH_DEFAULT = false;   // KT1ReticleBatch: off until its picture has been compared on a screen (release 1288)

struct ReticleTone { float grey, alpha; };
struct ReticlePoint {
	float x, y, z, r, g, b, a;
	bool operator==(const ReticlePoint&) const = default;
};

// what one unit's marker is made from
struct ReticleSite { float x, z, base, half, stroke, share; };

struct ReticleStyle {
	float lift, step, glow;                        // elmos
	ReticleTone edge, out, white;                  // the dark band under the stroke, the glow's rim, the stroke
};

class ReticleMesh {
public:
	// all glows, then all strokes, so a neighbour's glow never covers a stroke
	template<class Height> const std::vector<ReticlePoint>& Build(const std::vector<ReticleSite>& sites, const ReticleStyle& look, const Height& height) {
		points.clear();
		strokes.clear();
		constexpr std::array<Xz, 4> SIGNS{{{1.0f, 1.0f}, {-1.0f, 1.0f}, {-1.0f, -1.0f}, {1.0f, -1.0f}}};
		for (const auto& p: sites) for (const auto& s: SIGNS) {
			const float h = p.stroke * 0.5f, glow = look.glow * p.share;
			Rims(p, ReticleBracket(p.half, s.x, s.z, p.share), {-h - glow, -h, h, h + glow}, look, height);
			enum { InRim, InEdge, OutEdge, OutRim };// DESIGN: the four lines along a bracket
			Band(points, InEdge, OutEdge, look.edge, look.edge);
			Band(points, OutEdge, OutRim, look.edge, look.out);
			Band(points, InEdge, InRim, look.edge, look.out);
			Band(strokes, InEdge, OutEdge, look.white, look.white);
		}
		if (!strokes.empty()) {
			points.push_back(points.back());
			points.push_back(strokes.front());
			points.insert(points.end(), strokes.begin(), strokes.end());
		}
		return points;
	}

private:
	using Offsets = std::array<float, 4>;
	struct Spot { float x, y, z; };

	// the points of a bracket's lines at the four offsets across it, split so they follow the slope; mitred joins
	template<class Height> void Rims(const ReticleSite& p, const Bracket& pts, const Offsets& offsets, const ReticleStyle& look, const Height& height) {
		const auto off = MitreOffsets(pts);
		rims.clear();
		for (size_t i = 0; i + 1 < pts.size(); ++i) {
			const float sx = pts[i + 1].x - pts[i].x, sz = pts[i + 1].z - pts[i].z;
			const int steps = std::max(1, static_cast<int>(std::ceil(std::hypot(sx, sz) / look.step)));
			for (int j = i == 0 ? 0 : 1; j <= steps; ++j) {
				const float t = static_cast<float>(j) / static_cast<float>(steps);
				const float x = p.x + pts[i].x + sx * t, z = p.z + pts[i].z + sz * t;
				const float ox = off[i].x + (off[i + 1].x - off[i].x) * t, oz = off[i].z + (off[i + 1].z - off[i].z) * t;
				auto& row = rims.emplace_back();
				for (size_t k = 0; k < offsets.size(); ++k) {
					const float px = x + ox * offsets[k], pz = z + oz * offsets[k];
					row[k] = {px, std::max(height(px, pz), p.base) + look.lift, pz};
				}
			}
		}
	}
	// one band between two of the lines; two points without area join it to the band before (each has an even number, so no side flips)
	void Band(std::vector<ReticlePoint>& out, int a, int b, const ReticleTone& ta, const ReticleTone& tb) const {
		const auto at = [&](size_t i, int line, const ReticleTone& t) {
			const Spot& s = rims[i][line];
			return ReticlePoint{s.x, s.y, s.z, t.grey, t.grey, t.grey, t.alpha};
		};
		if (!out.empty()) {
			out.push_back(out.back());
			out.push_back(at(0, a, ta));
		}
		for (size_t i = 0; i < rims.size(); ++i) {
			out.push_back(at(i, a, ta));
			out.push_back(at(i, b, tb));
		}
	}

	std::vector<std::array<Spot, 4>> rims;
	std::vector<ReticlePoint> points, strokes;     // kept, so a picture allocates nothing
};

} // namespace KT1::Core::Input

#endif
