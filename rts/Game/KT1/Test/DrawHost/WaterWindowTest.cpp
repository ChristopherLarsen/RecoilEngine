/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 draw host, engine-free: where in the picture water can be seen (Core/DrawHost/WaterWindow.h)

#include "../KT1Test.h"

#include <array>
#include <cmath>
#include <vector>

#include "Game/KT1/Core/DrawHost/WaterWindow.h"

using KT1::Core::DrawHost::WaterCells;
using KT1::Core::DrawHost::WaterWindow;

namespace {

constexpr int SQUARES = 128, WIDTH = 1600, HEIGHT = 900;
constexpr float SQUARE = 8.0f;

struct Ground {
	std::vector<float> h = std::vector<float>((SQUARES + 1) * (SQUARES + 1), 50.0f);
	float& At(int x, int z) { return h[z * (SQUARES + 1) + x]; }
	WaterCells Cells() const { WaterCells c; c.Build(h.data(), SQUARES, SQUARES); return c; }
};

using Vec = std::array<float, 3>;
float Dot(const Vec& a, const Vec& b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
Vec Cross(const Vec& a, const Vec& b) { return {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]}; }
Vec Unit(Vec a) { const float n = std::sqrt(Dot(a, a)); for (float& v: a) v /= n; return a; }

// projection times view, column by column
std::array<float, 16> Camera(const Vec& eye, const Vec& at) {
	const Vec f = Unit({at[0] - eye[0], at[1] - eye[1], at[2] - eye[2]});
	const Vec r = Unit(Cross(f, std::fabs(f[1]) > 0.99f ? Vec{0, 0, -1} : Vec{0, 1, 0})), u = Cross(r, f);
	const float sy = 1.0f / std::tan(0.4f), sx = sy * HEIGHT / WIDTH;
	std::array<float, 16> m{};
	for (int i = 0; i < 3; ++i) { m[i * 4] = sx * r[i]; m[i * 4 + 1] = sy * u[i]; m[i * 4 + 2] = f[i]; m[i * 4 + 3] = f[i]; }
	m[12] = -sx * Dot(r, eye); m[13] = -sy * Dot(u, eye); m[14] = -Dot(f, eye); m[15] = -Dot(f, eye);
	return m;
}

WaterWindow See(const WaterCells& c, const std::array<float, 16>& m) { return c.Window(m.data(), WIDTH, HEIGHT, SQUARE); }

} // namespace

KT1_CASE("DRAWHOST-WATER-NONE", "land has no window, a lake beside the view has none, a lake in the view has a part, the sea has all") {
	Ground land;
	const auto down = Camera({512, 300, 512}, {512, 0, 512});   // 400 by 230 elmos of ground
	KT1_CHECK(!See(land.Cells(), down).any);
	Ground beside = land;
	beside.At(4, 4) = -10;
	KT1_CHECK(!See(beside.Cells(), down).any);
	Ground lake = land;
	lake.At(70, 60) = -10;
	const WaterWindow part = See(lake.Cells(), down);
	KT1_CHECK(part.any && (part.Width() < WIDTH || part.Height() < HEIGHT));
	Ground sea;
	for (float& v: sea.h) v = -10;
	KT1_CHECK(See(sea.Cells(), down) == (WaterWindow{true, 0, 0, WIDTH, HEIGHT}));
	KT1_CHECK(!See(sea.Cells(), Camera({512, 300, 512}, {512, 600, 500})).any);   // looks at the sky
}

KT1_CASE("DRAWHOST-WATER-SAFE", "no water point that is in the picture lies outside the window, from any side, close or far") {
	Ground g;
	for (int z = 10; z < 50; ++z) for (int x = 70; x < 90; ++x) g.At(x, z) = -20;
	for (int z = 100; z < 110; ++z) for (int x = 5; x < 12; ++x) g.At(x, z) = 2;     // under the crests only
	const WaterCells cells = g.Cells();
	bool safe = true;
	int seen = 0, whole = 0, none = 0;
	for (int turn = 0; turn < 24; ++turn) for (const float up: {15.0f, 80.0f, 400.0f, 2500.0f}) for (const float away: {10.0f, 300.0f, 1500.0f}) {
		const float a = turn * 6.2831853f / 24;
		const Vec at = {300.0f + 20 * turn, 0, 350}, eye = {at[0] + away * std::cos(a), up, at[2] + away * std::sin(a)};
		const auto m = Camera(eye, at);
		const WaterWindow w = See(cells, m);
		none += !w.any;
		whole += w.any && w.Width() == WIDTH && w.Height() == HEIGHT;
		for (int z = 0; z <= SQUARES; ++z) for (int x = 0; x <= SQUARES; ++x) for (const float y: {-3.0f, 0.0f, 3.0f}) {
			if (g.At(x, z) > 3) continue;
			const float px = x * SQUARE, pz = z * SQUARE;
			const float cw = m[3] * px + m[7] * y + m[11] * pz + m[15];
			if (cw <= 0.01f) continue;
			const float sx = ((m[0] * px + m[4] * y + m[8] * pz + m[12]) / cw + 1) * WIDTH / 2, sy = ((m[1] * px + m[5] * y + m[9] * pz + m[13]) / cw + 1) * HEIGHT / 2;
			if (sx < 0 || sy < 0 || sx >= WIDTH || sy >= HEIGHT) continue;
			++seen;
			safe &= w.any && sx >= w.x0 && sx <= w.x1 && sy >= w.y0 && sy <= w.y1;
		}
	}
	KT1_CHECK(safe);
	KT1_CHECK(seen > 1000 && none > 10 && whole < 200);   // the views are not all of one kind
}

KT1_CASE("DRAWHOST-WATER-DUG", "ground dug or raised in a match counts at once, also on the line between two cells") {
	Ground g;
	WaterCells cells = g.Cells();
	KT1_CHECK(!cells.Wet(0, 0) && !cells.Wet(1, 1));
	g.At(32, 32) = -5;   // the corner that four cells share
	cells.Update(g.h.data(), 32, 32, 32, 32);
	KT1_CHECK(cells.Wet(0, 0) && cells.Wet(1, 0) && cells.Wet(0, 1) && cells.Wet(1, 1) && !cells.Wet(2, 2));
	g.At(32, 32) = 50;
	cells.Update(g.h.data(), 32, 32, 32, 32);
	KT1_CHECK(!cells.Wet(0, 0) && !cells.Wet(1, 1));
	g.At(SQUARES, SQUARES) = -5;   // the map's last corner
	cells.Update(g.h.data(), SQUARES, SQUARES, SQUARES, SQUARES);
	KT1_CHECK(cells.Wet(3, 3));
}

KT1_CASE("DRAWHOST-WATER-GROW", "a window grows no further than the picture, and none stays none") {
	KT1_CHECK((WaterWindow{true, 10, 100, 200, 890}).Grown(64, WIDTH, HEIGHT) == (WaterWindow{true, 0, 36, 264, HEIGHT}));
	KT1_CHECK(!WaterWindow{}.Grown(64, WIDTH, HEIGHT).any);
}
