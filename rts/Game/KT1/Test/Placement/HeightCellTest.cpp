/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Placement: one height cell's two surfaces (MOV-008 v3, DS-000231/232).

#include "../KT1Test.h"

#include "Game/KT1/Core/Placement/HeightCell.h"

#include <cmath>

using KT1::Core::Placement::FirstHitAlong;
using KT1::Core::Placement::HeightCell;
using KT1::Core::Placement::SkipAbove;

namespace {
bool Near(float a, float b, float within = 1e-3f) { return std::abs(a - b) <= within; }
// The cell of both findings: only its top right corner is low.
const HeightCell TWISTED{309.7508f, 280.1846f, 309.7508f, 309.6870f};
} // namespace

KT1_CASE("MOV-008-BILINEAR", "a height query is bilinear between the four corners of its cell") {
	KT1_CHECK(Near(TWISTED.Height(0.5f, 0.5f), 302.3433f));      // two triangles gave 294.9677
	KT1_CHECK(Near(TWISTED.Height(0.25f, 0.75f), 309.7508f + 0.25f * (0.25f * (280.1846f - 309.7508f) + 0.75f * (309.6870f - 309.7508f))));
	// the corners themselves, each in its own place
	const HeightCell c{1, 2, 4, 8};
	KT1_CHECK(c.Height(0, 0) == 1 && c.Height(1, 0) == 2 && c.Height(0, 1) == 4 && c.Height(1, 1) == 8);
	KT1_CHECK(c.Height(0.5f, 0.5f) == 3.75f);
	// a cell read from a map 3 corners wide
	const float map[] = {0, 1, 2,  10, 11, 12,  20, 21, 29};
	const HeightCell last = HeightCell::At(map, 4, 3);
	KT1_CHECK(last.h00 == 11 && last.h10 == 12 && last.h01 == 21 && last.h11 == 29);
}

KT1_CASE("MOV-008-PLANE", "on flat and evenly sloping cells standing height and ray surface are one") {
	const HeightCell flat{50.3f, 50.3f, 50.3f, 50.3f}, slope{10, 14, 7, 11};
	for (float fx : {0.0f, 0.3f, 0.5f, 0.9f, 1.0f}) {
		for (float fz : {0.0f, 0.2f, 0.5f, 0.8f, 1.0f}) {
			KT1_CHECK(flat.Height(fx, fz) == 50.3f && flat.Face(fx, fz) == 50.3f);
			KT1_CHECK(Near(slope.Height(fx, fz), 10 + 4 * fx - 3 * fz, 1e-5f) && Near(slope.Face(fx, fz), slope.Height(fx, fz), 1e-5f));
		}
	}
}

KT1_CASE("MOV-008-SURFACES", "in a twisted cell the two surfaces part by a quarter of the twist at most, and not on its edges") {
	const float twist = TWISTED.h00 + TWISTED.h11 - TWISTED.h10 - TWISTED.h01;
	KT1_CHECK(Near(TWISTED.Face(0.5f, 0.5f) - TWISTED.Height(0.5f, 0.5f), twist / 4));
	for (int i = 0; i <= 10; ++i) {
		const float f = i / 10.0f;
		KT1_CHECK(Near(TWISTED.Face(f, 0), TWISTED.Height(f, 0)) && Near(TWISTED.Face(f, 1), TWISTED.Height(f, 1)));
		KT1_CHECK(Near(TWISTED.Face(0, f), TWISTED.Height(0, f)) && Near(TWISTED.Face(1, f), TWISTED.Height(1, f)));
		for (int j = 0; j <= 10; ++j)
			KT1_CHECK(std::abs(TWISTED.Face(f, j / 10.0f) - TWISTED.Height(f, j / 10.0f)) <= twist / 4 + 1e-3f);
	}
}

KT1_CASE("HIT-TERR-DIAGONAL", "a ray meets the triangles split from the top left corner to the bottom right one") {
	// down through the middle: the split line is at 309.7189 there and the ray at 310, still above it; it goes in just past the
	// line, where the far triangle falls to the low corner: 324.5020 - 29.5662 x = 360 - 100 x at x = 0.50399, 309.6009 high.
	// Split the other way the middle was at 294.9677
	const float t = TWISTED.Hit({0.4f, 320, 0.5f}, {0.6f, 300, 0.5f});
	KT1_CHECK(t >= 0 && Near(320 - 20 * t, 309.6009f, 0.002f));
	// nearly level over the middle, below the split line: into the ground on the left of it
	KT1_CHECK(TWISTED.Hit({0.9f, 303, 0.1f}, {0.1f, 302, 0.9f}) >= 0);
	KT1_CHECK(TWISTED.Hit({0.1f, 312, 0.9f}, {0.9f, 311, 0.1f}) == -1);   // above it all the way
	// over the low corner only
	KT1_CHECK(TWISTED.Hit({1.0f, 291, 0.0f}, {0.9f, 290, 0.1f}) == -1);
	KT1_CHECK(TWISTED.Hit({1.0f, 291, 0.0f}, {0.6f, 290, 0.4f}) >= 0);
}

KT1_CASE("HIT-TERR-FIRST", "a ray through both triangles stops at the first, whichever way it runs") {
	const HeightCell ridge{10, 0, 0, 10};   // high along the split line
	const float there = ridge.Hit({1, 6, 0}, {0, 4, 1}), back = ridge.Hit({0, 6, 1}, {1, 4, 0});
	KT1_CHECK(Near(there, 6.0f / 22) && Near(back, 6.0f / 22));   // 6 - 2t = 20t
	// down into a valley: the far triangle takes it, not the near one's plane carried on
	const HeightCell valley{0, 10, 10, 0};
	const float far = valley.Hit({1, 12, 0}, {0, 0, 1});   // the near side 10 - 20t stays below 12 - 12t; 12 - 12t = 20t - 10
	KT1_CHECK(Near(far, 22.0f / 32));
}

KT1_CASE("HIT-TERR-START", "a start on the surface pointing down hits at once; one under it, or rising, hits nothing") {
	const HeightCell flat{5, 5, 5, 5};
	KT1_CHECK(flat.Hit({0.3f, 5, 0.3f}, {0.6f, 4, 0.6f}) == 0);
	KT1_CHECK(flat.Hit({0.3f, 4, 0.3f}, {0.6f, 3, 0.6f}) == -1);
	KT1_CHECK(flat.Hit({0.3f, 4, 0.3f}, {0.6f, 6, 0.6f}) == -1);
	KT1_CHECK(flat.Hit({0.3f, 5, 0.3f}, {0.6f, 6, 0.6f}) == -1);
}

KT1_CASE("HIT-TERR-LAST-SQUARE", "a ray along one row of squares is tested against the square it ends in, either way") {
	const float map[] = {0, 0, 0, 0,  0, 0, 0, 0};   // three flat squares in a row
	const auto along = [&](HeightCell::Point a, HeightCell::Point b) {
		return FirstHitAlong(int(a.fx), int(b.fx), [&](int x) {
			return HeightCell::At(map, x, 4).Hit({a.fx - x, a.y, a.fz}, {b.fx - x, b.y, b.fz});
		});
	};
	KT1_CHECK(Near(along({0.5f, 9, 0.5f}, {2.75f, -1, 0.5f}), 0.9f));      // down in the last of three
	KT1_CHECK(Near(along({2.5f, 9, 0.5f}, {0.25f, -1, 0.5f}), 0.9f));      // and backwards
	KT1_CHECK(Near(along({0.5f, 9, 0.2f}, {1.5f, -1, 0.7f}), 0.9f));       // two squares, not quite along the axis
	KT1_CHECK(Near(along({0.5f, 1, 0.5f}, {2.5f, -9, 0.5f}), 0.1f));       // the first is still the first
	KT1_CHECK(along({0.5f, 9, 0.5f}, {2.75f, 1, 0.5f}) == -1);             // ends above the ground
	int visits = 0;
	KT1_CHECK(FirstHitAlong(4, 4, [&](int) { ++visits; return -2.0f; }) == -1 && visits == 1);
}

KT1_CASE("HIT-TERR-ABOVE", "a step that ends above the map's highest ground meets no ground; one that crosses it starts there") {
	KT1_CHECK(SkipAbove(103.2f, 101.1f, 20) == -1);   // the mortar's pieces of film L21727 burst here
	KT1_CHECK(SkipAbove(21, 20.001f, 20) == -1 && SkipAbove(50, 50, 20) == -1 && SkipAbove(30, 40, 20) == -1);
	KT1_CHECK(SkipAbove(20, 10, 20) == 0 && SkipAbove(5, 40, 20) == 0);
	KT1_CHECK(Near(SkipAbove(25, 15, 20), 0.5f) && SkipAbove(25, 20, 20) == 1);
	// a piece falls over flat ground at 20: every step but the last is clear, and the last one crosses it
	float y = 103.2f, vy = -0.8f;
	int clear = 0;
	for (;; ++clear) {
		vy -= 0.0435556f;
		if (SkipAbove(y, y + vy, 20) >= 0) break;
		y += vy;
		KT1_CHECK(y > 20);
	}
	KT1_CHECK(clear >= 40 && y + vy <= 20);
}

KT1_CASE("HIT-TERR-SEAM", "no ray slips between two cells or between a cell's two triangles") {
	const float map[] = {3, 9, 1,  7, 2, 8};   // two cells side by side
	const HeightCell a = HeightCell::At(map, 0, 3), b = HeightCell::At(map, 1, 3);
	for (int i = 0; i <= 200; ++i) {
		const float x = 0.9f + i * 0.001f;
		for (float z : {0.0f, 0.5f, 0.95f, 1.0f}) {
			const float ta = a.Hit({x, 20, z}, {x + 0.003f, 0, z}), tb = b.Hit({x - 1, 20, z}, {x + 0.003f - 1, 0, z});
			KT1_CHECK(ta >= 0 || tb >= 0);
			if (ta >= 0 && tb >= 0) KT1_CHECK(Near(ta, tb, 2e-3f));
		}
	}
}
