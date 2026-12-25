/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 PTH-003: the reach fill over rows of bits (Core/Move/ReachRows.h) against the plain one (ReachFlood.h).

#include "../KT1Test.h"

#include <algorithm>
#include <cstdint>
#include <vector>

#include "Game/KT1/Core/Move/ReachFlood.h"
#include "Game/KT1/Core/Move/ReachRows.h"
#include "Game/KT1/Core/Move/ReachTiles.h"

using namespace KT1::Core::Move;

namespace {
struct Dice {
	std::uint32_t seed;
	int operator()(int n) { seed = seed * 1664525u + 1013904223u; return int((seed >> 8) % std::uint32_t(n)); }
};
}

KT1_CASE("MOVE-REACH-RINGS", "the rings hand squares out as the heap does: nearest first, then the lower index, whatever comes in between") {
	Dice dice{11};
	ReachRings rings;
	for (int n = 0; n < 40; ++n) {
		const int most = n % 2 == 0 ? 300 : 200000;
		std::vector<std::uint64_t> heap;
		rings.Begin(most);
		bool same = rings.Empty() && rings.Pop() == -1;
		for (int i = 0; i < 6000; ++i) {
			if (dice(100) < (i / 1500 % 2 == 0 ? 70 : 35)) {
				const int distSq = dice(8) == 0 ? most : dice(most + 1);
				ReachHeap::Push(heap, ReachHeap::Key(distSq, i));
				rings.Push(distSq, i);
			} else {
				same = same && rings.Empty() == heap.empty();
				const int want = heap.empty() ? -1 : ReachHeap::IndexOf(ReachHeap::Pop(heap));
				same = same && rings.Pop() == want;
			}
		}
		KT1_CHECK(same);
	}
}

KT1_CASE("MOVE-REACH-ROWS-TILE", "a tile looked up in rows says of each square what the footprint test says, at the map's edges too, and what was known stays") {
	Dice dice{3};
	ReachRows rows;
	for (int n = 0; n < 60; ++n) {
		const int W = n % 3 == 0 ? 128 : 101 + n % 7, H = n % 3 == 0 ? 96 : 75;
		const int fx = n % 20 == 19 ? 35 : 1 + dice(12), fz = n % 20 == 18 ? 33 : 1 + dice(12);
		std::vector<ReachSquare> ground(W * H, ReachSquare::Open);
		for (ReachSquare& s: ground) {
			const int d = dice(400);
			s = d < n % 5 * 2 ? ReachSquare::Closed : d < 24 ? ReachSquare::Ask : ReachSquare::Open;
		}
		const int edgeX = dice(6), edgeZ = dice(6);
		const auto square = [&](int x, int z) { return ground[z * W + x]; };
		const auto fitsX = [&](int x) { return x >= edgeX; };
		const auto fitsZ = [&](int z) { return z < H - edgeZ; };
		const auto ask = [](int x, int z) { return (x * 7 + z * 3) % 5 != 0; };
		const auto stands = [&](int x, int z) {
			return fitsX(x) && fitsZ(z) && FootprintStands(W, H, x - (fx >> 1), z - (fz >> 1), fx, fz, square, [&] { return ask(x, z); });
		};
		rows.Begin(W, H);
		const int kx = dice(W), kz = dice(H);
		const bool other = !stands(kx, kz);
		rows.Learn(kx, kz, other);
		rows.Touch(0, H - 1);
		for (int z = 0; z < H; z += ReachRows::SIDE)
			for (int x = 0; x < W; x += ReachRows::SIDE)
				LearnTile(rows, W, H, x, z, fx, fz, square, fitsX, fitsZ, ask);
		int wrong = 0;
		for (int z = 0; z < H; ++z)
			for (int x = 0; x < W; ++x)
				wrong += !rows.Known(x, z) || rows.Open(x, z) != ((x == kx && z == kz) ? other : stands(x, z));
		KT1_CHECK(wrong == 0);
	}
}

KT1_CASE("MOVE-REACH-ROWS-SAME", "the fill over rows enters the same squares in the same order as the plain fill, and ends the same way") {
	Dice dice{5};
	ReachRows rows;   // kept from fill to fill, as the engine does
	int reached = 0, limited = 0, shutIn = 0, blockedStart = 0;
	for (int n = 0; n < 160; ++n) {
		const int W = n % 40 < 20 ? 192 : 171, H = n % 40 < 20 ? 160 : 90;
		std::vector<std::uint8_t> open(W * H, 1);
		const int wall = n % 3 == 0 ? H / 2 : -1;
		for (int i = 0; i < W * H; ++i)
			if (dice(100) < n % 5 * 9 || i / W == wall) open[i] = 0;
		const int s = n % 8 == 0 ? dice(2) * (H - 1) * W + dice(2) * (W - 1) : dice(W * H), g = dice(W * H);
		const bool seedFits = n % 10 != 0;
		open[s] = seedFits;
		const int limit = n % 4 == 0 ? 1 + dice(4000) : W * H + 1;
		ReachGoal goal{g % W, g / W, g % W, g / W};
		if (n % 7 == 0) goal = {g % W, g / W, g % W + 6, g / W + 3};   // a rectangle, over the edge at times
		const auto plain = [&] {
			std::vector<std::uint32_t> seen(W * H, 0);
			std::vector<std::uint64_t> heap;
			std::vector<int> order;
			const auto r = BestFirstFlood(W, H, limit, s % W, s / W, seedFits, goal, 1, seen, heap,
				[&](int x, int z) { return x >= 0 && z >= 0 && x < W && z < H && open[z * W + x] != 0; },
				[&](int x, int z, int i, std::int64_t dSq) { order.insert(order.end(), {x, z, i, int(dSq)}); });
			order.insert(order.end(), {r.pushed, r.reached, r.limited});
			reached += r.reached;
			limited += r.limited;
			shutIn += !r.reached && !r.limited;
			blockedStart += !seedFits && r.pushed > 1;
			return order;
		};
		const auto inRows = [&] {
			std::vector<int> order;
			rows.Begin(W, H);
			rows.rings.Begin(goal.FarthestSq(W, H));
			const auto r = BestFirstRows(W, limit, s % W, s / W, seedFits, goal, rows, [&](int x, int z) {
				if (n % 2 == 0) {
					rows.Learn(x, z, open[z * W + x] != 0);
				} else {
					const int tx = x / ReachRows::SIDE * ReachRows::SIDE, tz = z / ReachRows::SIDE * ReachRows::SIDE;
					rows.Touch(tz, std::min(tz + ReachRows::SIDE, H) - 1);
					LearnTile(rows, W, H, tx, tz, 1, 1, [&](int sx, int sz) { return open[sz * W + sx] != 0 ? ReachSquare::Open : ReachSquare::Closed; },
						[](int) { return true; }, [](int) { return true; }, [](int, int) { return true; });
				}
			}, [&](int x, int z, int i, std::int64_t dSq) { order.insert(order.end(), {x, z, i, int(dSq)}); });
			order.insert(order.end(), {r.pushed, r.reached, r.limited});
			return order;
		};
		KT1_CHECK(plain() == inRows());
	}
	KT1_CHECK(reached > 20 && limited > 10 && shutIn > 10 && blockedStart > 3);
}
