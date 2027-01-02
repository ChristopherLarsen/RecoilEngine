/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */

#include "../KT1Test.h"

#include "Game/KT1/Core/HudKit/Plate.h"

using namespace KT1::Core::HudKit;

namespace {

PlateStyle Hull(float dp) {              // the mock-up's plate at rest (docs/ui/concepts/src/kit.js hull)
	const auto byte = [](int rgb, float a) { return Straight(((rgb >> 16) & 255) / 255.0f, ((rgb >> 8) & 255) / 255.0f, (rgb & 255) / 255.0f, a); };
	return {byte(0x20272b, 0.48f), byte(0x14191c, 0.48f), byte(0xffffff, 0.25f), byte(0xffffff, 0.10f), byte(0x070a0c, 176 / 255.0f),
		byte(0x9fadb2, 0.8f), std::max(1.0f, std::round(2 * dp)), std::max(1.0f, std::round(2 * dp))};
}

// what the triangles leave at a point, over nothing
PlateColour At(const PlateMesh& mesh, float x, float y) {
	PlateColour out;
	for (std::size_t i = 0; i + 2 < mesh.indices.size(); i += 3) {
		const auto &a = mesh.vertices[mesh.indices[i]], &b = mesh.vertices[mesh.indices[i + 1]], &c = mesh.vertices[mesh.indices[i + 2]];
		const float area = (b.x - a.x) * (c.y - a.y) - (c.x - a.x) * (b.y - a.y);
		if (std::abs(area) < 1e-6f) continue;
		const float v = ((x - a.x) * (c.y - a.y) - (c.x - a.x) * (y - a.y)) / area, w = ((b.x - a.x) * (y - a.y) - (x - a.x) * (b.y - a.y)) / area;
		if (v < 0 || w < 0 || v + w > 1) continue;
		out = Over(Mix(Mix(a.colour, b.colour, v), c.colour, v < 1 ? w : 0), out);
	}
	return out;
}
bool Near(float a, float b, float by = 0.004f) { return std::abs(a - b) <= by; }

// the mock-up's own layers at a height inside the plate, away from its edge
PlateColour Wanted(const PlateStyle& s, float y, float height) {
	const auto grad = Mix(s.top, s.bottom, y / height);
	return Over(s.cover, Over(static_cast<int>(y / s.band) % 2 == 0 ? s.light : s.dark, grad));
}

} // namespace

KT1_CASE("HUDKIT-PLATE-CORNERS", "each of the sixteen corner sets, at 720p, 1080p and 4K: cut corners are empty, square ones and the inside are filled") {
	for (const float dp: {1280.0f / 1536.0f, 1.0f, 2.0f}) for (int set = 0; set < 16; ++set) {
		const float w = std::round(250 * dp), h = std::round(104 * dp), c = 18 * dp;
		PlateCuts cut;
		for (int i = 0; i < 4; ++i) cut[i] = (set >> i & 1) != 0 ? c : 0.0f;
		const auto style = Hull(dp);
		const auto mesh = BuildPlate(w, h, cut, style);
		const std::array<std::array<float, 2>, 4> corner{{{0.5f, 0.5f}, {w - 0.5f, 0.5f}, {w - 0.5f, h - 0.5f}, {0.5f, h - 0.5f}}};
		for (int i = 0; i < 4; ++i) {
			const float a = At(mesh, corner[i][0], corner[i][1]).a;
			KT1_CHECK(cut[i] > 0.0f ? a == 0.0f : a > 0.9f);
			if (cut[i] <= 0.0f) continue;
			// along the cut's middle: nothing 2 px outside the line, the edge 1 px inside it, no edge further in than its width
			const float sx = i == 0 || i == 3 ? 1.0f : -1.0f, sy = i < 2 ? 1.0f : -1.0f, mx = (sx > 0 ? 0 : w) + sx * c / 2, my = (sy > 0 ? 0 : h) + sy * c / 2;
			const auto on = [&](float in) { return At(mesh, mx + sx * in * 0.7071f, my + sy * in * 0.7071f); };
			KT1_CHECK_EQ(on(-2.0f).a, 0.0f);
			KT1_CHECK(on(1.0f).a > 0.9f);
			KT1_CHECK(on(style.line + 1.5f).a < 0.9f && on(style.line + 1.5f).a > 0.7f);
		}
		for (const float y: {h * 0.3f + 0.25f, h * 0.5f + 0.25f, h * 0.7f + 0.25f}) {
			const auto got = At(mesh, w * 0.5f + 0.3f, y), want = Wanted(style, y, h);
			KT1_CHECK(Near(got.r, want.r) && Near(got.g, want.g) && Near(got.b, want.b) && Near(got.a, want.a));
		}
	}
}

KT1_CASE("HUDKIT-PLATE-BANDS", "the bands are level, start with the light one at the top and keep one height down the plate") {
	const auto style = Hull(1.0f);
	const auto mesh = BuildPlate(332, 104, {}, style);
	for (int y = 4; y < 100; ++y) {
		const auto a = At(mesh, 60.3f, y + 0.5f), b = At(mesh, 300.3f, y + 0.5f);
		KT1_CHECK(Near(a.r, b.r) && Near(a.a, b.a));
		KT1_CHECK((At(mesh, 60.3f, y + 0.5f).r > At(mesh, 60.3f, (y / 4 * 4) + 2.5f).r) == (y % 4 < 2));
	}
}

KT1_CASE("HUDKIT-PLATE-SHARED-EDGE", "a plate that reaches left covers its neighbour's edge line and nothing more") {
	const auto style = Hull(1.0f);
	const auto mesh = BuildPlate(368, 104, {0, 18, 0, 0}, style, 2.0f);
	KT1_CHECK(At(mesh, -1.0f, 52.3f).a > 0.9f);
	KT1_CHECK_EQ(At(mesh, -2.5f, 52.3f).a, 0.0f);
	KT1_CHECK(At(mesh, 1.0f, 52.3f).a < 0.9f);
}

KT1_CASE("HUDKIT-PLATE-PLAIN", "one colour, no bands and no edge draws a cut tile; an empty box and too large cuts are safe") {
	const auto blue = Straight(0.2f, 0.3f, 0.4f, 1.0f);
	PlateStyle tile;
	tile.top = tile.bottom = blue;
	const auto mesh = BuildPlate(42, 42, {0, 0, 12, 0}, tile);
	KT1_CHECK(Near(At(mesh, 20.3f, 20.4f).g, 0.3f) && Near(At(mesh, 20.3f, 20.4f).a, 1.0f));
	KT1_CHECK_EQ(At(mesh, 41.0f, 41.0f).a, 0.0f);
	KT1_CHECK(BuildPlate(0, 20, {}, tile).indices.empty());
	for (const auto& v: BuildPlate(20, 10, {90, 90, 90, 90}, Hull(1.0f)).vertices) KT1_CHECK(v.x >= -0.01f && v.x <= 20.01f && v.y >= -0.01f && v.y <= 10.01f);
}

KT1_CASE("HUDKIT-PLATE-STEP", "the upper side goes down or up by a slant: empty over the low half, an even edge along all of it, one layer everywhere") {
	for (const float dp: {1.0f, 2.0f}) for (const bool down: {true, false}) {
		const float w = 1920 * dp, h = 196 * dp, deep = 36 * dp, at = 1130 * dp;
		auto style = Hull(dp);
		style.step = down ? deep : -deep;
		style.stepAt = at;
		const auto mesh = BuildPlate(w, h, {}, style);
		const auto a = [&](float x, float y) { return At(mesh, x + 0.3f, y + 0.4f).a; };
		const float high = down ? 400 * dp : 1700 * dp, low = down ? 1700 * dp : 400 * dp;
		KT1_CHECK(a(high, 0) > 0.9f && a(high, deep + 6 * dp) < 0.9f && a(high, deep + 6 * dp) > 0.7f);
		KT1_CHECK(a(low, 0) == 0.0f && a(low, deep - 2) == 0.0f && a(low, deep) > 0.9f);
		KT1_CHECK(a(low, deep + 6 * dp) < 0.9f && a(low, deep + 6 * dp) > 0.7f);
		for (const float t: {0.1f, 0.5f, 0.9f}) {
			const float x = at + deep * t, y = down ? deep * t : deep * (1 - t), in = down ? -0.7071f : 0.7071f;
			const auto on = [&](float by) { return At(mesh, x + in * by, y + 0.7071f * by).a; };
			KT1_CHECK_EQ(on(-2.0f), 0.0f);
			KT1_CHECK(on(1.0f) > 0.9f);
			KT1_CHECK(on(style.line + 1.5f) < 0.9f && on(style.line + 1.5f) > 0.7f);
		}
		for (const float y: {h * 0.5f + 0.25f, h * 0.7f + 0.25f}) {
			const auto got = At(mesh, at + deep * 0.5f + 0.3f, y), want = Wanted(style, y, h);
			KT1_CHECK(Near(got.r, want.r) && Near(got.a, want.a));
		}
	}
	for (const float step: {-900.0f, 900.0f}) for (const float at: {-50.0f, 500.0f}) {   // too large and out of place is safe
		auto style = Hull(1.0f);
		style.step = step;
		style.stepAt = at;
		for (const auto& v: BuildPlate(200, 40, {9, 9, 9, 9}, style).vertices) KT1_CHECK(v.x >= -1.5f && v.x <= 201.5f && v.y >= -0.01f && v.y <= 40.01f);
	}
}

KT1_CASE("HUDKIT-PLATE-BAR", "the line under a title: its lower corners are cut over its whole height") {
	const auto live = Straight(0.75f, 0.9f, 0.94f, 1.0f);
	PlateStyle bar;
	bar.top = bar.bottom = live;
	const auto mesh = BuildPlate(190, 7, {0, 0, 7, 7}, bar);
	KT1_CHECK(At(mesh, 95.3f, 0.4f).a == 1.0f && At(mesh, 95.3f, 6.4f).a == 1.0f);
	KT1_CHECK(At(mesh, 1.8f, 0.4f).a > 0.9f && At(mesh, 1.8f, 4.4f).a == 0.0f && At(mesh, 9.3f, 6.4f).a == 1.0f);
	KT1_CHECK(At(mesh, 188.2f, 4.4f).a == 0.0f);
}

KT1_CASE("HUDKIT-PLATE-HOLE", "a frame round the engine's map: nothing over the map, plate all round it, also behind a cut corner") {
	for (const float dp: {1.0f, 2.0f}) {
		const float side = 216 * dp, c = 18 * dp;
		auto style = Hull(dp);
		style.hole = 6 * dp;
		style.holeCut = 12.5f * dp;
		const auto mesh = BuildPlate(side, side, {0, c, 0, 0}, style);
		const auto a = [&](float x, float y) { return At(mesh, x * dp + 0.3f, y * dp + 0.3f).a; };
		KT1_CHECK(a(7, 7) == 0.0f && a(108, 108) == 0.0f && a(208, 208) == 0.0f && a(7, 208) == 0.0f);
		KT1_CHECK(a(4, 100) > 0.5f && a(211, 100) > 0.5f && a(100, 4) > 0.5f && a(100, 211) > 0.5f);
		KT1_CHECK(a(206, 12) > 0.5f);     // between the plate's cut and the map's
		KT1_CHECK(a(194, 16) == 0.0f);    // the map
		KT1_CHECK(a(214, 2) == 0.0f);     // outside
	}
}
