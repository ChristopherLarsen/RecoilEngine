/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// The picture of a Bulkhead plate: a box with cut corners, a vertical gradient with level bands under a dark cover, and an even
// edge. One mesh of plain coloured triangles, so it is sharp at every size and needs no texture and no offscreen layer.
// No engine include: tested engine-free (Test/HudKit/PlateTest.cpp).

#ifndef KT1_CORE_HUD_KIT_PLATE_H
#define KT1_CORE_HUD_KIT_PLATE_H

#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

namespace KT1::Core::HudKit {

struct PlateColour { float r = 0, g = 0, b = 0, a = 0; };   // 0 to 1, colour times alpha

inline PlateColour Straight(float r, float g, float b, float a) { return {r * a, g * a, b * a, a}; }
inline PlateColour Over(const PlateColour& front, const PlateColour& back) {
	const float rest = 1.0f - front.a;
	return {front.r + back.r * rest, front.g + back.g * rest, front.b + back.b * rest, front.a + back.a * rest};
}
inline PlateColour Mix(const PlateColour& a, const PlateColour& b, float t) {
	return {a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t, a.a + (b.a - a.a) * t};
}

struct PlateStyle {                      // sizes in pixels
	PlateColour top, bottom;             // the gradient
	PlateColour light, dark;             // the bands over it: a light one first, then a dark one, `band` high each
	PlateColour cover;                   // over both
	PlateColour edge;
	float band = 0;                      // 0: no bands
	float line = 0;                      // the edge's width; 0: no edge
	float hole = 0, holeCut = 0;         // the plate is a frame this wide round something the engine draws; the length off the hole's cut corners
};

struct PlateVertex { float x, y; PlateColour colour; };
struct PlateMesh {
	std::vector<PlateVertex> vertices;
	std::vector<int> indices;

	void Quad(const PlateVertex& a, const PlateVertex& b, const PlateVertex& c, const PlateVertex& d) {   // round the shape
		const int first = static_cast<int>(vertices.size());
		vertices.insert(vertices.end(), {a, b, c, d});
		indices.insert(indices.end(), {first, first + 1, first + 2, first, first + 2, first + 3});
	}
};

using PlateCuts = std::array<float, 4>;  // the length cut off both sides at the top left, top right, bottom right, bottom left

// `reach`: how far the plate goes out on its left, so that two panels side by side share one edge line
inline PlateMesh BuildPlate(float width, float height, PlateCuts cut, const PlateStyle& style, float reach = 0.0f) {
	PlateMesh out;
	if (!(width > 0.0f) || !(height > 0.0f)) return out;
	const float x0 = -reach, w = width;
	const float most = std::min(width + reach, height) * 0.5f;
	for (float& c: cut) c = std::clamp(c, 0.0f, most);

	// a slanted side ends half a pixel inside its line and fades out over one pixel: the level sides are on whole pixels already
	const float half = std::sqrt(0.5f);   // half a pixel across a 45 degree line, measured along a side
	PlateCuts solid = cut, faded = cut;
	for (int i = 0; i < 4; ++i) if (cut[i] > 0.0f) {
		solid[i] = std::min(cut[i] + half, most);
		faded[i] = std::max(cut[i] - half, 0.0f);
	}

	const auto left = [&](float y) { return x0 + std::max({0.0f, solid[0] - y, solid[3] - (height - y)}); };
	const auto right = [&](float y) { return w - std::max({0.0f, solid[1] - y, solid[2] - (height - y)}); };
	const auto fill = [&](float y, bool light) {
		PlateColour colour = Mix(style.top, style.bottom, std::clamp(y / height, 0.0f, 1.0f));
		if (style.band > 0.0f) colour = Over(light ? style.light : style.dark, colour);
		return Over(style.cover, colour);
	};

	const float in = std::min(style.hole, most);
	const auto holeCut = [&](int i) { return cut[i] > 0.0f ? std::clamp(style.holeCut, 0.0f, std::max(0.0f, height * 0.5f - in)) : 0.0f; };
	const auto holeLeft = [&](float y) { return x0 + in + std::max({0.0f, holeCut(0) - (y - in), holeCut(3) - (height - in - y)}); };
	const auto holeRight = [&](float y) { return w - in - std::max({0.0f, holeCut(1) - (y - in), holeCut(2) - (height - in - y)}); };

	std::vector<float> rows{0.0f, height, solid[0], solid[1], height - solid[2], height - solid[3]};
	if (in > 0.0f) for (const float y: {in, in + holeCut(0), in + holeCut(1), height - in, height - in - holeCut(2), height - in - holeCut(3)}) rows.push_back(y);
	if (style.band > 0.0f) for (float y = style.band; y < height; y += style.band) rows.push_back(y);
	std::sort(rows.begin(), rows.end());
	constexpr float LEAST = 1e-3f;       // DESIGN: pixels; a thinner row shows nothing
	float from = 0.0f;
	for (const float to: rows) {
		if (to - from < LEAST) continue;
		const bool light = style.band <= 0.0f || static_cast<int>((from + to) * 0.5f / style.band) % 2 == 0;
		const auto a = fill(from, light), b = fill(to, light);
		if (in > 0.0f && from > in - LEAST && to < height - in + LEAST) {
			out.Quad({left(from), from, a}, {holeLeft(from), from, a}, {holeLeft(to), to, b}, {left(to), to, b});
			out.Quad({holeRight(from), from, a}, {right(from), from, a}, {right(to), to, b}, {holeRight(to), to, b});
		} else out.Quad({left(from), from, a}, {right(from), from, a}, {right(to), to, b}, {left(to), to, b});
		from = to;
	}

	// the outline's corners, two a corner, going round; a square corner's two are one
	using Point = std::array<float, 2>;
	const auto outline = [&](const PlateCuts& c, float in) {
		// a line `in` pixels inside a slanted side meets the one inside a level side this much further along
		const auto along = [&](int i) { return c[i] > 0.0f ? std::max(in, c[i] + in * (std::sqrt(2.0f) - 1.0f)) : in; };
		return std::array<Point, 8>{{{x0 + in, along(0)}, {x0 + along(0), in}, {w - along(1), in}, {w - in, along(1)},
			{w - in, height - along(2)}, {w - along(2), height - in}, {x0 + along(3), height - in}, {x0 + in, height - along(3)}}};
	};
	if (style.line > 0.0f && style.edge.a > 0.0f) {
		const auto outer = outline(solid, 0.0f), inner = outline(solid, std::min(style.line, most));
		for (std::size_t i = 0; i < outer.size(); ++i) {
			const std::size_t next = (i + 1) % outer.size();
			if (std::hypot(outer[next][0] - outer[i][0], outer[next][1] - outer[i][1]) < LEAST) continue;
			const auto at = [&](const Point& p) { return PlateVertex{p[0], p[1], style.edge}; };
			out.Quad(at(outer[i]), at(outer[next]), at(inner[next]), at(inner[i]));
		}
	}
	const auto near = outline(solid, 0.0f), far = outline(faded, 0.0f);
	for (std::size_t corner = 0; corner < cut.size(); ++corner) {
		if (cut[corner] <= 0.0f) continue;
		const std::size_t a = corner * 2, b = a + 1;
		const auto colour = [&](const Point& p) {
			const auto under = fill(p[1], true);
			return style.line > 0.0f ? Over(style.edge, under) : under;
		};
		const PlateColour none;
		out.Quad({far[a][0], far[a][1], none}, {far[b][0], far[b][1], none}, {near[b][0], near[b][1], colour(near[b])},
			{near[a][0], near[a][1], colour(near[a])});
	}
	return out;
}

} // namespace KT1::Core::HudKit

#endif
