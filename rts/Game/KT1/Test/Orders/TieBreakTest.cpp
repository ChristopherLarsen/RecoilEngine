/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 PTH-003 R1, ties: the points asked nearest first, and those surely out of reach answered without a fill (Core/Orders/TieBreak.h,
// Core/Move/ReachPockets.h), against every point filled for in turn, on random maps: the same point must be chosen.

#include "../KT1Test.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdint>
#include <vector>

#include "Game/KT1/Core/Move/ReachFlood.h"
#include "Game/KT1/Core/Move/ReachPockets.h"
#include "Game/KT1/Core/Orders/TieBreak.h"

using namespace KT1::Core::Move;
using namespace KT1::Core::Orders;

namespace {

constexpr int SQ = 8;

struct Dice {
	std::uint32_t seed;
	int operator()(int n) { seed = seed * 1664525u + 1013904223u; return int((seed >> 8) % std::uint32_t(n)); }
};

// a map of open squares with lakes, walls with gaps, yards and single rocks, and the fill the engine runs on it
struct Ground {
	int W, H, limit;
	bool even;                       // an even footprint stands on the squares' corners
	std::vector<std::uint8_t> open;
	std::vector<std::uint32_t> seen;
	std::uint32_t gen = 0;
	int fills = 0;
	long squares = 0;

	Ground(Dice& dice, int n) : W(n % 2 ? 160 : 131), H(n % 2 ? 120 : 144), even(n % 4 < 2), open(W * H, 1), seen(W * H, 0) {
		limit = n % 5 == 0 ? W * H : 300 + dice(n % 3 == 0 ? 2500 : 9000);
		for (int lakes = dice(9); lakes > 0; --lakes) {
			const int x = dice(W), z = dice(H), r = 3 + dice(26);
			Each([&](int i, int k) { return (i - x) * (i - x) + (k - z) * (k - z) < r * r; }, 0);
			if (dice(3) == 0)        // an island, or a yard in a ring
				Each([&](int i, int k) { return (i - x) * (i - x) + (k - z) * (k - z) < (r - 2) * (r - 2); }, 1);
		}
		for (int walls = dice(5); walls > 0; --walls) {
			const int at = dice(W), gap = dice(H + 40);
			Each([&](int i, int k) { return i == at && std::abs(k - gap) > 1; }, 0);
		}
		const int rocks = dice(4) * 6;
		for (std::uint8_t& o: open)
			if (dice(100) < rocks) o = 0;
	}
	template<class In> void Each(const In& in, std::uint8_t v) {
		for (int z = 0; z < H; ++z)
			for (int x = 0; x < W; ++x)
				if (in(x, z)) open[z * W + x] = v;
	}
	bool Opens(int x, int z) const { return x >= 0 && z >= 0 && x < W && z < H && open[z * W + x] != 0; }
	int Square(float v, int cells) const { return int(std::clamp(v / SQ + (even ? 0.5f : 0.0f), 0.0f, float(cells - 1))); }
	float Centre(int c) const { return (c + (even ? 0.0f : 0.5f)) * SQ; }

	struct Result { FloodResult flood; bool has = false; float x = 0, z = 0; };
	template<class Visit> FloodResult Flood(int sx, int sz, bool fits, int gx, int gz, const Visit& visit) {
		std::vector<std::uint64_t> heap;
		++fills;
		const auto r = BestFirstFlood(W, H, limit, sx, sz, fits, {gx, gz, gx, gz}, ++gen, seen, heap, [&](int x, int z) { return Opens(x, z); }, visit);
		squares += r.pushed;
		return r;
	}
	// the unit on (sx, sz), the goal at (px, pz): the best place entered, by the goal, then the unit, then the index
	Result Fill(int sx, int sz, float ux, float uz, float px, float pz) {
		Result r;
		float bestGoal = 0, bestUnit = 0;
		int best = -1;
		const auto consider = [&](int x, int z) {
			const float cx = Centre(x), cz = Centre(z), g = TieGap2(cx, cz, px, pz), u = TieGap2(cx, cz, ux, uz);
			const int i = z * W + x;
			if (best < 0 || g < bestGoal || (g == bestGoal && (u < bestUnit || (u == bestUnit && i < best)))) {
				best = i;
				bestGoal = g;
				bestUnit = u;
			}
		};
		if (Opens(sx, sz)) consider(sx, sz);
		r.flood = Flood(sx, sz, Opens(sx, sz), Square(px, W), Square(pz, H), [&](int x, int z, int, std::int64_t) { consider(x, z); });
		r.has = best >= 0;
		if (r.has) {
			r.x = Centre(best % W);
			r.z = Centre(best / W);
		}
		return r;
	}
};

} // namespace

KT1_CASE("ORD-TIE-SAME", "of the points as near a goal out of reach, the nearest first and the shut ones unfilled choose the point that all in turn choose") {
	Dice dice{29};
	int cases = 0, wrong = 0, other = 0, limited = 0, blocked = 0, wrongShut = 0, shut = 0, asked = 0;
	int fillsOld = 0, fillsNew = 0;
	long squaresOld = 0, squaresNew = 0;
	for (int n = 0; n < 4000; ++n) {
		Ground g(dice, n);
		for (int u = 0; u < 3; ++u) {
			const auto place = [&](int cells) { return u == 0 ? float(dice(cells) * SQ + (g.even ? 0 : 4)) : dice(cells * SQ * 16) / 16.0f; };
			TieAsk t;
			t.ux = place(g.W);
			t.uz = place(g.H);
			t.gx = place(g.W);
			t.gz = place(g.H);
			t.mapX = float(g.W * SQ);
			t.mapZ = float(g.H * SQ);
			t.tolerance = 1;
			t.points = 16;
			t.exact = n % 6 != 5;
			const int sx = g.Square(t.ux, g.W), sz = g.Square(t.uz, g.H);
			const auto first = g.Fill(sx, sz, t.ux, t.uz, t.gx, t.gz);
			if (first.flood.reached || !first.has) continue;
			++cases;
			limited += first.flood.limited;
			blocked += !g.Opens(sx, sz);
			const float r = std::sqrt(TieGap2(first.x, first.z, t.gx, t.gz));
			const auto point = [&](int k, float& x, float& z) {
				const float a = k * 3.14159265f / 8;
				x = t.gx + r * std::cos(a);
				z = t.gz + r * std::sin(a);
			};
			const auto fill = [&](int, float x, float z) {
				const auto a = g.Fill(sx, sz, t.ux, t.uz, x, z);
				return TieAnswer{a.flood.reached, a.has, a.x, a.z};
			};
			float ax = first.x, az = first.z, bx = first.x, bz = first.z;
			g.fills = 0;
			g.squares = 0;
			BreakTiesInTurn(t, r, point, fill, ax, az);
			fillsOld += g.fills;
			squaresOld += g.squares;
			g.fills = 0;
			g.squares = 0;
			ReachPockets pockets;
			std::vector<std::pair<float, float>> closed;
			BreakTiesNearest(t, r, point, [&](int k, float x, float z) {
				++asked;
				const int gx = g.Square(x, g.W), gz = g.Square(z, g.H);
				if (!pockets.Shut(g.W, g.H, sx, sz, gx, gz, [&](int i, int j) { return g.Opens(i, j); },
						[&](const auto& visit) { return g.Flood(gx, gz, true, sx, sz, [&](int, int, int i, std::int64_t) { visit(i); }); }))
					return fill(k, x, z);
				++shut;
				closed.emplace_back(x, z);
				return TieAnswer{};
			}, bx, bz);
			fillsNew += g.fills;
			squaresNew += g.squares;
			for (const auto& [x, z]: closed)
				wrongShut += fill(0, x, z).reached;
			wrong += ax != bx || az != bz;
			other += ax != first.x || az != first.z;
		}
	}
	std::printf("ties: %d cases (%d hit the limit, %d from a blocked square), %d took another point, %d chosen otherwise; %d asked, %d shut (%d wrongly); fills %d -> %d, squares %ld -> %ld\n",
		cases, limited, blocked, other, wrong, asked, shut, wrongShut, fillsOld, fillsNew, squaresOld, squaresNew);
	KT1_CHECK_EQ(wrong, 0);
	KT1_CHECK_EQ(wrongShut, 0);
	KT1_CHECK(cases > 2000 && limited > 500 && blocked > 200 && other > 200 && shut > 1000);   // the maps hold what is meant to be compared
	KT1_CHECK(squaresNew * 2 < squaresOld);
}

KT1_CASE("ORD-TIE-EQUAL", "points equally near the unit: the first of the turn is kept, whichever is asked first") {
	TieAsk t{100, 100, 100, 100, 1000, 1000, 1, 16, false};
	const auto point = [](int k, float& x, float& z) {
		constexpr float D[4][2] = {{30, 0}, {0, 30}, {-30, 0}, {0, -30}};
		x = 100 + D[k % 4][0];
		z = 100 + D[k % 4][1];
	};
	const auto ask = [](int k, float x, float z) { return TieAnswer{k % 4 != 0, true, x, z}; };
	float ax = 131, az = 100, bx = 131, bz = 100;
	BreakTiesInTurn(t, 30, point, ask, ax, az);
	BreakTiesNearest(t, 30, point, ask, bx, bz);
	KT1_CHECK(ax == 100 && az == 130);
	KT1_CHECK(ax == bx && az == bz);

	// asked first for its own place, and yet no nearer where the footprint stands
	t = {0, 100, 100, 100, 1000, 1000, 1000, 2, true};
	const auto two = [](int k, float& x, float& z) { x = 100; z = k == 0 ? 130 : 128; };
	const auto stands = [](int k, float, float) { return TieAnswer{true, true, 100, k == 0 ? 126.0f : 74.0f}; };
	ax = bx = 140;
	az = bz = 100;
	BreakTiesInTurn(t, 100, two, stands, ax, az);
	BreakTiesNearest(t, 100, two, stands, bx, bz);
	KT1_CHECK(az == 126 && ax == bx && az == bz);
}
