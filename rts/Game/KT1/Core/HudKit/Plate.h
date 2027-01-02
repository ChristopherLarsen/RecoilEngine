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
	// The upper side has a step: from `stepAt` on, a 45 degree slant to the right leads `step` down, or up when it is negative. The lower half's
	// own upper corner is square. Not for a frame.
	float step = 0, stepAt = 0;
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
	const float side = std::min(width + reach, height), most = side * 0.5f;
	const float step = style.hole > 0.0f ? 0.0f : std::clamp(style.step, -most, most), deep = std::abs(step);
	if (step > 0.0f) cut[1] = 0.0f;
	if (step < 0.0f) cut[0] = 0.0f;
	for (float& c: cut) c = std::clamp(c, 0.0f, side);
	// two cuts that meet on one side share it
	const auto share = [&cut](int a, int b, float length) {
		const float both = cut[a] + cut[b];
		if (both <= length) return;
		cut[a] *= length / both;
		cut[b] *= length / both;
	};
	share(0, 3, height);
	share(1, 2, height);
	share(0, 1, width + reach);
	share(3, 2, width + reach);

	// a slanted side ends half a pixel inside its line and fades out over one pixel: the level sides are on whole pixels already
	const float half = std::sqrt(0.5f);   // half a pixel across a 45 degree line, measured along a side
	PlateCuts solid = cut, faded = cut;
	for (int i = 0; i < 4; ++i) if (cut[i] > 0.0f) {
		solid[i] = std::min(cut[i] + half, std::max(cut[i], height - cut[3 - i]));   // 3 - i: the other cut on the same side
		faded[i] = std::max(cut[i] - half, 0.0f);
	}

	// the step's slant at a height, `in` pixels inside its line, measured along a side
	const float room = style.line + 1.0f, first = x0 + room;   // its edge line stays inside the box
	const float stepAt = std::clamp(style.stepAt, first, std::max(first, w - deep - room));
	const auto slant = [&](float y, float in) { return step > 0.0f ? stepAt + y - in : stepAt + deep - y + in; };
	bool above = false;                  // the row stands beside the step
	const auto left = [&](float y) {
		const float plain = x0 + std::max({0.0f, solid[0] - y, solid[3] - (height - y)});
		return step < 0.0f && above ? std::max(plain, slant(y, half)) : plain;
	};
	const auto right = [&](float y) {
		const float plain = w - std::max({0.0f, solid[1] - y, solid[2] - (height - y)});
		return step > 0.0f && above ? std::min(plain, slant(y, half)) : plain;
	};
	const auto fill = [&](float y, bool light) {
		PlateColour colour = Mix(style.top, style.bottom, std::clamp(y / height, 0.0f, 1.0f));
		if (style.band > 0.0f) colour = Over(light ? style.light : style.dark, colour);
		return Over(style.cover, colour);
	};

	const float in = std::min(style.hole, most);
	const auto holeCut = [&](int i) { return cut[i] > 0.0f ? std::clamp(style.holeCut, 0.0f, std::max(0.0f, height * 0.5f - in)) : 0.0f; };
	const auto holeLeft = [&](float y) { return x0 + in + std::max({0.0f, holeCut(0) - (y - in), holeCut(3) - (height - in - y)}); };
	const auto holeRight = [&](float y) { return w - in - std::max({0.0f, holeCut(1) - (y - in), holeCut(2) - (height - in - y)}); };

	std::vector<float> rows{0.0f, height, solid[0], solid[1], height - solid[2], height - solid[3], deep};
	if (in > 0.0f) for (const float y: {in, in + holeCut(0), in + holeCut(1), height - in, height - in - holeCut(2), height - in - holeCut(3)}) rows.push_back(y);
	if (style.band > 0.0f) for (float y = style.band; y < height; y += style.band) rows.push_back(y);
	std::sort(rows.begin(), rows.end());
	constexpr float LEAST = 1e-3f;       // DESIGN: pixels; a thinner row shows nothing
	float from = 0.0f;
	for (const float to: rows) {
		if (to - from < LEAST) continue;
		above = (from + to) * 0.5f < deep;
		const bool light = style.band <= 0.0f || static_cast<int>((from + to) * 0.5f / style.band) % 2 == 0;
		const auto a = fill(from, light), b = fill(to, light);
		if (in > 0.0f && from > in - LEAST && to < height - in + LEAST) {
			out.Quad({left(from), from, a}, {holeLeft(from), from, a}, {holeLeft(to), to, b}, {left(to), to, b});
			out.Quad({holeRight(from), from, a}, {right(from), from, a}, {right(to), to, b}, {holeRight(to), to, b});
		} else out.Quad({left(from), from, a}, {right(from), from, a}, {right(to), to, b}, {left(to), to, b});
		from = to;
	}

	// the outline's corners, two a corner, going round; a square corner's two are one. The step's two stand between the upper corners.
	using Point = std::array<float, 2>;
	const auto outline = [&](const PlateCuts& c, float in) {
		// a line `in` pixels inside a slanted side meets the one inside a level side this much further along
		const auto along = [&](int i) { return c[i] > 0.0f ? std::max(in, c[i] + in * (std::sqrt(2.0f) - 1.0f)) : in; };
		const float upLeft = step < 0.0f ? deep : 0.0f, upRight = step > 0.0f ? deep : 0.0f;
		return std::array<Point, 8>{{{x0 + in, upLeft + along(0)}, {x0 + along(0), upLeft + in}, {w - along(1), upRight + in}, {w - in, upRight + along(1)},
			{w - in, height - along(2)}, {w - along(2), height - in}, {x0 + along(3), height - in}, {x0 + in, height - along(3)}}};
	};
	// where the line `in` pixels inside the slant meets the level ones; the slant itself is `back` inside its place
	const auto bend = [&](float back, float in) {
		const float over = back + in * std::sqrt(2.0f), high = in, low = deep + in;
		return step > 0.0f ? std::array<Point, 2>{{{slant(high, over), high}, {slant(low, over), low}}} : std::array<Point, 2>{{{slant(low, over), low}, {slant(high, over), high}}};
	};
	if (style.line > 0.0f && style.edge.a > 0.0f) {
		const float thick = std::min(style.line, most);
		const auto round = [&](float in) {
			const auto corners = outline(solid, in);
			std::vector<Point> all(corners.begin(), corners.end());
			if (const auto two = bend(half, in); deep > 0.0f) all.insert(all.begin() + 2, two.begin(), two.end());
			return all;
		};
		const auto outer = round(0.0f), inner = round(thick);
		for (std::size_t i = 0; i < outer.size(); ++i) {
			const std::size_t next = (i + 1) % outer.size();
			if (std::hypot(outer[next][0] - outer[i][0], outer[next][1] - outer[i][1]) < LEAST) continue;
			const auto at = [&](const Point& p) { return PlateVertex{p[0], p[1], style.edge}; };
			out.Quad(at(outer[i]), at(outer[next]), at(inner[next]), at(inner[i]));
		}
	}
	const auto fade = [&](const Point& farA, const Point& farB, const Point& nearB, const Point& nearA) {
		const auto colour = [&](const Point& p) {
			const auto under = fill(p[1], true);
			return style.line > 0.0f ? Over(style.edge, under) : under;
		};
		const PlateColour none;
		out.Quad({farA[0], farA[1], none}, {farB[0], farB[1], none}, {nearB[0], nearB[1], colour(nearB)}, {nearA[0], nearA[1], colour(nearA)});
	};
	const auto near = outline(solid, 0.0f), far = outline(faded, 0.0f);
	for (std::size_t corner = 0; corner < cut.size(); ++corner) {
		const std::size_t a = corner * 2, b = a + 1;
		if (cut[corner] > 0.0f) fade(far[a], far[b], near[b], near[a]);
	}
	if (deep > 0.0f) {
		const auto inside = bend(half, 0.0f), outside = bend(-half, 0.0f);
		fade(outside[0], outside[1], inside[1], inside[0]);
	}
	return out;
}

} // namespace KT1::Core::HudKit

#endif
