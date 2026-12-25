/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 PTH-003: the tiles a long reach fill looks at ahead (Core/Move/ReachTiles.h).

#include "../KT1Test.h"

#include <algorithm>
#include <vector>

#include "Game/KT1/Core/Move/ReachFlood.h"
#include "Game/KT1/Core/Move/ReachTiles.h"

using namespace KT1::Core::Move;

KT1_CASE("MOVE-REACH-TILES", "a fill takes each tile once, the asked square's first, and its tiles cover the map to the edge; the next fill starts anew") {
	constexpr int W = 100, H = 70, MOST = 5;   // tiles of 32 do not fit: 4 x 3, the last ones cut
	ReachTiles tiles;
	std::vector<int> now;
	for (const std::uint32_t fill: {1u, 2u, 1u}) {   // 1 again: the numbers started over
		tiles.Begin(W, H, fill);
		std::vector<int> seen(W * H, 0);
		for (int i = 0; i < W * H; i += 7) {
			const int x = i % W, z = i / W;
			const bool known = seen[i] != 0;
			tiles.Take(x, z, MOST, now);
			KT1_CHECK(now.empty() == known && int(now.size()) <= MOST);
			bool first = true, holds = known;
			for (const int t: now) {
				tiles.Squares(t, W, H, [&](int sx, int sz) {
					seen[sz * W + sx]++;
					holds = holds || (first && sx == x && sz == z);
				});
				first = false;
			}
			KT1_CHECK(holds);
		}
		KT1_CHECK(std::all_of(seen.begin(), seen.end(), [](int n) { return n == 1; }));
	}
}

KT1_CASE("MOVE-REACH-TILES-SAME", "a fill that looks its squares up tile by tile enters the same squares in the same order") {
	constexpr int W = 192, H = 160;
	std::uint32_t seed = 5;
	const auto random = [&seed](int n) { seed = seed * 1664525u + 1013904223u; return int((seed >> 8) % std::uint32_t(n)); };
	int looked = 0;
	for (int n = 0; n < 24; ++n) {
		std::vector<std::uint8_t> open(W * H, 1);
		for (int i = 0; i < W * H; ++i)
			if (random(100) < n % 4 * 8 || (n % 2 == 0 && i / W == 90)) open[i] = 0;
		const int s = 20 * W + random(W), g = 140 * W + random(W), limit = n % 3 == 0 ? 9000 : W * H;
		open[s] = 1;
		const auto fill = [&](ReachTiles* tiles) {
			std::vector<std::uint32_t> seen(W * H, 0);
			std::vector<std::uint64_t> heap;
			std::vector<int> memo(W * H, -1), now, order;
			const auto standable = [&](int x, int z) {
				if (x < 0 || z < 0 || x >= W || z >= H) return false;
				int& m = memo[z * W + x];
				if (m < 0 && tiles != nullptr && tiles->Due()) {
					tiles->Take(x, z, 6, now);
					for (const int t: now) tiles->Squares(t, W, H, [&](int sx, int sz) { memo[sz * W + sx] = open[sz * W + sx]; });
				}
				if (m < 0) m = open[z * W + x];
				return m != 0;
			};
			const auto r = BestFirstFlood(W, H, limit, s % W, s / W, true, ReachGoal{g % W, g / W, g % W, g / W}, 1, seen, heap, standable,
				[&](int, int, int i, std::int64_t) { order.push_back(i); });
			order.push_back(r.pushed);
			order.push_back(r.reached * 2 + r.limited);
			return order;
		};
		ReachTiles tiles;
		tiles.Begin(W, H, 1);
		KT1_CHECK(fill(nullptr) == fill(&tiles));
		looked += tiles.Looked();
	}
	KT1_CHECK(looked > 8);
}
