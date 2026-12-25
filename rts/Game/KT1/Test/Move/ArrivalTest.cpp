/* This file is part of the Spring engine (GPL v2 or later), see LICENSE.html */
// KT1 regression cases for queued movement and exact goals.

#include "../KT1Test.h"

#include <algorithm>
#include <cmath>
#include <functional>
#include <queue>
#include <vector>

#include "Game/KT1/Core/Move/Arrival.h"
#include "Game/KT1/Core/Move/ReachFlood.h"
#include "Game/KT1/Core/Move/ReachGrid.h"
#include "Game/KT1/Core/Orders/QueueHandling.h"

using namespace KT1::Core::Move;

namespace {

struct TravelCommand {
	int id;
	int GetID() const { return id; }
};

} // namespace

KT1_CASE("MOVE-OCCUPANCY", "03-093: one cell may contain both an ignored occupant and a newly blocking structure") {
	const auto blocked = [](int object) { return object == 2; };
	KT1_CHECK(AnyOccupant(std::vector<int>{1, 2}, blocked));
	KT1_CHECK(AnyOccupant(std::vector<int>{2, 1}, blocked));
	KT1_CHECK(!AnyOccupant(std::vector<int>{1}, blocked));
	KT1_CHECK(!AnyOccupant(std::vector<int>{}, blocked));
}

KT1_CASE("MOVE-GAP-TRAFFIC", "03-117: mixed footprints fit, leave centre spacing and choose a stable predecessor") {
	KT1_CHECK(!SingleFileGap(1, 2, 3));
	KT1_CHECK(SingleFileGap(2, 2, 3) && SingleFileGap(3, 2, 3));
	KT1_CHECK(!SingleFileGap(4, 2, 3));
	KT1_CHECK(QueueSpacing(16, 24) == 20 && QueueSpacing(24, 16) == 20);
	KT1_CHECK(QueueSpacing(16, 16) == 16 && QueueSpacing(16, 0) == 16);
	KT1_CHECK(NearerPredecessor(10, 8, 2, 8, 3));
	KT1_CHECK(!NearerPredecessor(10, 8, 3, 8, 2));
	KT1_CHECK(NearerPredecessor(10, 7, 3, 11, 2));
	KT1_CHECK(NearerPredecessor(10, 7, 3, 6, 2));
	KT1_CHECK(NearerPredecessor(10, 11, 3, 12, 2));
}

KT1_CASE("MOVE-REACH-CENTRE", "03-091: odd and even footprints have different centre grids and turn with the facing") {
	const auto north = ReachGrid::Oriented(16, 24, 2, 3, 8, false);
	const auto east = ReachGrid::Oriented(16, 24, 2, 3, 8, true);
	KT1_CHECK(north.x.span == 2 && north.z.span == 3);
	KT1_CHECK(east.x.span == 3 && east.z.span == 2);
	KT1_CHECK(north.x.Centre(north.x.Nearest(15.9f, 32, 8), 8) == 16);
	KT1_CHECK(north.z.Centre(north.z.Nearest(15.9f, 32, 8), 8) == 12);
	KT1_CHECK(east.x.Centre(east.x.Nearest(15.9f, 32, 8), 8) == 12);
	KT1_CHECK(east.z.Centre(east.z.Nearest(15.9f, 32, 8), 8) == 16);
	KT1_CHECK(!north.x.Fits(0, 32, 8) && north.x.Fits(1, 32, 8) && north.x.Fits(31, 32, 8));
	KT1_CHECK(!north.z.Fits(0, 32, 8) && north.z.Fits(1, 32, 8) && !north.z.Fits(31, 32, 8));
}

KT1_CASE("MOVE-REACH-MARGIN", "03-091: fractional sides cover whole cells and the wider definition sets the map margin") {
	const auto grid = ReachGrid::Oriented(5.6f, 8.8f, 2, 4, 8, false);
	KT1_CHECK(grid.x.span == 1 && grid.z.span == 2);
	KT1_CHECK(!grid.x.Fits(0, 32, 8) && !grid.z.Fits(1, 32, 8));
	KT1_CHECK(grid.x.Fits(1, 32, 8) && grid.z.Fits(2, 32, 8));
	KT1_CHECK(grid.x.Start(248, 32, 8) == 30 && grid.z.Start(240, 32, 8) == 30);
	KT1_CHECK(grid.x.Start(8, 32, 8) == 1 && grid.z.Start(16, 32, 8) == 2);
	const auto turned = ReachGrid::Oriented(5.6f, 8.8f, 2, 4, 8, true);
	KT1_CHECK(turned.x.margin == 16 && turned.z.margin == 8);
	KT1_CHECK(turned.x.Start(16, 32, 8) == 2 && turned.z.Start(8, 32, 8) == 1);
}

KT1_CASE("MOVE-REACH-RECT", "04-009: probe the entire outward-rounded rectangle from the footprint origin") {
	const auto g = ReachGoal::Rectangle(32, 16, 9, 1, 2, 3, 64, 64, 8);
	KT1_CHECK(g.Contains(2, 1) && g.Contains(4, 2));
	KT1_CHECK(!g.Contains(1, 1) && !g.Contains(5, 2));
	KT1_CHECK_EQ(g.DistanceSq(4, 1), 0);
	KT1_CHECK_EQ(g.DistanceSq(7, 6), 25);
	const auto single = ReachGoal::Rectangle(8, 8, 8, 8, 1, 1, 64, 64, 8);
	KT1_CHECK(single.Contains(1, 1) && !single.Contains(2, 1));
	const auto outside = ReachGoal::Rectangle(512, 0, 520, 8, 1, 1, 64, 64, 8);
	KT1_CHECK(!outside.Contains(63, 0));
}

KT1_CASE("MOVE-AIR-RECT", "04-008: air goals use the nearest perimeter cell with stable corner and inside ties") {
	const ReachGoal g{2, 3, 8, 9};
	KT1_CHECK(g.NearestPerimeter(0, 12) == std::make_pair(2, 9));
	KT1_CHECK(g.NearestPerimeter(10, 4) == std::make_pair(8, 4));
	KT1_CHECK(g.NearestPerimeter(5, 6) == std::make_pair(2, 6));
	KT1_CHECK(g.NearestPerimeter(7, 8) == std::make_pair(7, 9));
	KT1_CHECK(g.NearestPerimeter(5, 4) == std::make_pair(5, 3));
	const ReachGoal point{2, 3, 2, 3};
	KT1_CHECK(point.NearestPerimeter(5, 7) == std::make_pair(2, 3));
}

KT1_CASE("MOVE-REACH-RANK", "03-091: closest to the click wins, then closest to the mover, then lower index") {
	// A blocked centre at 16. The click is just to its right, so the far shore wins despite the closer start.
	const auto near = ReachRank::At(8, 16, 1, 16.25f, 16, 0, 16);
	const auto far = ReachRank::At(24, 16, 3, 16.25f, 16, 0, 16);
	KT1_CHECK(far.Before(near) && !near.Before(far));
	const auto left = ReachRank::At(8, 16, 1, 16, 16, 0, 16);
	const auto right = ReachRank::At(24, 16, 3, 16, 16, 0, 16);
	KT1_CHECK(left.Before(right) && !right.Before(left));
	const auto a = ReachRank::At(8, 16, 1, 16, 16, 16, 0);
	const auto b = ReachRank::At(24, 16, 3, 16, 16, 16, 0);
	KT1_CHECK(a.Before(b) && !b.Before(a) && !a.Before(a));
}

KT1_CASE("MOVE-REACH-SHARED", "a unit in an area already filled gets the answer its own fill gives, for any start and goal") {
	constexpr int W = 40, H = 32, SQ = 8, LIMIT = 65536;
	struct Answer { bool shared = false, reached = false, limited = false; int best = -1, visited = 0; };
	std::uint32_t seed = 7;
	const auto random = [&seed](int n) { seed = seed * 1664525u + 1013904223u; return int((seed >> 8) % std::uint32_t(n)); };
	int sharedAnswers = 0, diagonalMaps = 0;
	for (int map = 0; map < 12; ++map) {
		// walls that leave closed rooms, some with diagonal steps between blocks, and loose blocks
		std::vector<std::uint8_t> open(W * H, 1);
		for (int i = 0; i < W * H; ++i) {
			const int x = i % W, z = i / W;
			if (x == 13 || z == 15 || (map % 2 == 1 && x - z == 9) || random(100) < 6 + map) open[i] = 0;
		}
		diagonalMaps += map % 2;
		const auto standable = [&](int x, int z) { return x >= 0 && z >= 0 && x < W && z < H && open[z * W + x] != 0; };
		std::vector<std::uint32_t> seen(W * H, 0);
		std::uint32_t gen = 0;
		ReachRegions regions;
		const ReachKey key{2, 1, 1, 4, 4, false};
		const auto ask = [&](ReachRegions* known, int s, int g, float px, float pz) {
			const auto rank = [&](int x, int z) {
				return ReachRank::At((x + 0.5f) * SQ, (z + 0.5f) * SQ, z * W + x, (g % W + 0.5f) * SQ, (g / W + 0.5f) * SQ, px, pz);
			};
			if (known != nullptr) {
				if (const auto* area = known->ShutIn(key, s % W, s / W, g % W, g / W, LIMIT))
					return Answer{true, false, false, ReachRegions::Nearest(*area, W, rank), int(area->squares.size())};
			}
			std::vector<std::uint64_t> heap;
			std::vector<int> squares{s};
			auto closest = rank(s % W, s / W);
			const auto flood = BestFirstFlood(W, H, LIMIT, s % W, s / W, true, ReachGoal{g % W, g / W, g % W, g / W}, ++gen, seen, heap, standable,
				[&](int x, int z, int i, std::int64_t) {
					squares.push_back(i);
					const auto candidate = rank(x, z);
					if (candidate.Before(closest)) closest = candidate;
				});
			if (known != nullptr && !flood.reached && !flood.limited) known->Add(key, W, squares);
			return Answer{false, flood.reached, flood.limited, closest.index, flood.pushed};
		};
		for (int n = 0; n < 400; ++n) {
			const int s = random(W * H), g = random(W * H);
			if (!open[s]) continue;
			const float px = (s % W + random(100) * 0.01f) * SQ, pz = (s / W + random(100) * 0.01f) * SQ;
			const Answer own = ask(nullptr, s, g, px, pz);
			const Answer same = ask(&regions, s, g, px, pz);
			KT1_CHECK(own.reached == same.reached && own.limited == same.limited);
			KT1_CHECK_EQ(own.best, same.best);
			KT1_CHECK_EQ(own.visited, same.visited);
			sharedAnswers += same.shared;
		}
		// another movement class, footprint or margin never takes these areas
		for (const ReachKey& other: {ReachKey{3, 1, 1, 4, 4, false}, ReachKey{2, 2, 1, 4, 4, false}, ReachKey{2, 1, 1, 4, 5, false}, ReachKey{2, 1, 1, 4, 4, true}}) {
			for (int s = 0; s < W * H; ++s) KT1_CHECK(regions.ShutIn(other, s % W, s / W, 0, 0, LIMIT) == nullptr);
		}
	}
	KT1_CHECK(diagonalMaps == 6 && sharedAnswers > 1000);
}

KT1_CASE("MOVE-REACH-ORDER", "the fill enters the squares a queue of (distance, index) pairs gives, in the same order, to a goal, a closed area's end or the limit") {
	constexpr int W = 96, H = 80;
	std::uint32_t seed = 11;
	const auto random = [&seed](int n) { seed = seed * 1664525u + 1013904223u; return int((seed >> 8) % std::uint32_t(n)); };
	std::vector<std::uint32_t> seen(W * H, 0);
	std::uint32_t gen = 0;
	int reached = 0, limited = 0, closed = 0;
	for (int n = 0; n < 240; ++n) {
		std::vector<std::uint8_t> open(W * H, 1);
		for (int i = 0; i < W * H; ++i)
			if (random(100) < n % 4 * 12 || (n % 3 == 0 && i % W == 50)) open[i] = 0;
		const auto standable = [&](int x, int z) { return x >= 0 && z >= 0 && x < W && z < H && open[z * W + x] != 0; };
		const int s = random(W * H), g = random(W * H), limit = n % 5 == 0 ? 300 : W * H;
		open[s] = 1;
		std::vector<int> got{s}, want{s};
		std::vector<std::uint64_t> heap;
		const ReachGoal goal{g % W, g / W, g % W, g / W};
		const FloodResult flood = BestFirstFlood(W, H, limit, s % W, s / W, true, goal, ++gen, seen, heap, standable,
			[&](int, int, int i, std::int64_t) { got.push_back(i); });
		using Item = std::pair<std::int64_t, int>;
		std::priority_queue<Item, std::vector<Item>, std::greater<Item>> queue;
		std::vector<std::uint8_t> in(W * H, 0);
		queue.push({goal.DistanceSq(s % W, s / W), s});
		in[s] = 1;
		bool done = s == g, over = false;
		for (int expanded = 0; !queue.empty() && !done; ++expanded) {
			if (expanded >= limit) { over = true; break; }
			const int c = queue.top().second;
			queue.pop();
			for (int k = 0; k < 9 && !done; ++k) {
				const int dx = k % 3 - 1, dz = k / 3 - 1, x = c % W + dx, z = c / W + dz;
				if (k == 4 || x < 0 || z < 0 || x >= W || z >= H || in[z * W + x] != 0) continue;
				if (dx != 0 && dz != 0 && (!standable(x, c / W) || !standable(c % W, z))) continue;
				in[z * W + x] = 1;
				if (!standable(x, z)) continue;
				queue.push({goal.DistanceSq(x, z), z * W + x});
				want.push_back(z * W + x);
				done = z * W + x == g;
			}
		}
		KT1_CHECK(got == want);
		KT1_CHECK(flood.reached == done && flood.limited == over);
		KT1_CHECK_EQ(flood.pushed, int(want.size()));
		reached += done;
		limited += over;
		closed += !done && !over;
	}
	KT1_CHECK(reached > 20 && limited > 5 && closed > 20);
	const std::uint64_t far = ReachHeap::Key(std::int64_t{2} * 16383 * 16383, 16384 * 16384 - 1);   // the largest map's farthest corner
	KT1_CHECK_EQ(ReachHeap::IndexOf(far), 16384 * 16384 - 1);
	KT1_CHECK(far > ReachHeap::Key(std::int64_t{2} * 16383 * 16383 - 1, 16384 * 16384 - 1));
}

KT1_CASE("MOVE-REACH-STANDS", "a footprint is asked about only where a square under it asks, and stands where every square and the asking say so") {
	constexpr int W = 24, H = 20;
	std::uint32_t seed = 5;
	const auto random = [&seed](int n) { seed = seed * 1664525u + 1013904223u; return int((seed >> 8) % std::uint32_t(n)); };
	std::vector<ReachSquare> map(W * H, ReachSquare::Open);
	for (ReachSquare& s : map) {
		const int r = random(40);
		s = r == 0 ? ReachSquare::Closed : r < 3 ? ReachSquare::Ask : ReachSquare::Open;
	}
	int stands = 0, asked = 0;
	for (int fx = 1; fx <= 5; ++fx) for (int fz = 1; fz <= 5; ++fz) for (int z0 = -2; z0 < H; ++z0) for (int x0 = -2; x0 < W; ++x0) {
		const bool yes = (x0 + z0 + fx) % 2 == 0;   // the asking's own answer
		bool off = false, shut = false, asks = false;
		for (int z = z0; z < z0 + fz; ++z) for (int x = x0; x < x0 + fx; ++x) {
			if (x < 0 || z < 0 || x >= W || z >= H) { off = true; continue; }
			shut |= map[z * W + x] == ReachSquare::Closed;
			asks |= map[z * W + x] == ReachSquare::Ask;
		}
		int calls = 0;
		const bool got = FootprintStands(W, H, x0, z0, fx, fz, [&](int x, int z) { return map[z * W + x]; }, [&] { ++calls; return yes; });
		KT1_CHECK(got == (!off && !shut && (!asks || yes)));
		KT1_CHECK_EQ(calls, int(!off && !shut && asks));
		stands += got;
		asked += calls;
	}
	KT1_CHECK(stands > 500 && asked > 500);
}

KT1_CASE("MOVE-REACH-SHARED-LIMIT", "an area larger than the caller's limit is not taken: its own fill would have ended undecided") {
	ReachRegions regions;
	const ReachKey key{1, 1, 1, 4, 4, false};
	regions.Add(key, 10, {11, 12, 13});
	KT1_CHECK(regions.ShutIn(key, 2, 1, 5, 5, 3) != nullptr);
	KT1_CHECK(regions.ShutIn(key, 2, 1, 5, 5, 2) == nullptr);
	KT1_CHECK(regions.ShutIn(key, 2, 1, 3, 1, 3) == nullptr);   // the goal is inside
	KT1_CHECK(regions.ShutIn(key, 4, 1, 5, 5, 3) == nullptr);   // the unit is outside
	regions.Clear();
	KT1_CHECK_EQ(regions.Size(), 0u);
}

KT1_CASE("MOVE-REACH-WIDE", "a unit on ground a fill was still spreading over at its limit is never shut in by its own fill") {
	constexpr int W = 40, H = 32, SQ = 8, LIMIT = 120;
	std::uint32_t seed = 11;
	const auto random = [&seed](int n) { seed = seed * 1664525u + 1013904223u; return int((seed >> 8) % std::uint32_t(n)); };
	int known = 0, shut = 0, smaller = 0;
	for (int map = 0; map < 12; ++map) {
		std::vector<std::uint8_t> open(W * H, 1);
		for (int i = 0; i < W * H; ++i) {
			const int x = i % W, z = i / W;
			if (x == 13 || z == 15 || (map % 2 == 1 && x - z == 9) || random(100) < 6 + map) open[i] = 0;
		}
		const auto square = [&](int x, int z) { return open[z * W + x] != 0 ? ReachSquare::Open : ReachSquare::Closed; };
		std::vector<std::uint32_t> seen(W * H, 0);
		std::uint32_t gen = 0;
		WideAreas wide;
		for (int n = 0; n < 600; ++n) {
			const int span = 1 + random(3), s = random(W * H), g = random(W * H);
			const auto standable = [&](int x, int z) {
				return x >= 0 && z >= 0 && x < W && z < H && FootprintStands(W, H, x - (span >> 1), z - (span >> 1), span, span, square, [] { return true; });
			};
			if (!standable(s % W, s / W)) continue;
			const ReachKey key{2, span, span, span * 4.0f, span * 4.0f, false};
			const bool holds = wide.Holds(key, s % W, s / W, SQ);
			std::vector<std::uint64_t> heap;
			std::vector<int> squares{s};
			const auto flood = BestFirstFlood(W, H, LIMIT, s % W, s / W, true, ReachGoal{g % W, g / W, g % W, g / W}, ++gen, seen, heap, standable,
				[&](int, int, int i, std::int64_t) { squares.push_back(i); });
			const bool shutIn = !flood.reached && !flood.limited;
			KT1_CHECK(!holds || !shutIn);
			known += holds;
			shut += shutIn;
			smaller += holds && !std::any_of(wide.areas.begin(), wide.areas.end(), [&](const WideAreas::Area& a) { return a.key == key && a.Has(s % W, s / W); });
			if (flood.limited && !holds) wide.Add(key, n, W, squares, {});
			KT1_CHECK(wide.areas.size() <= WideAreas::MOST);
		}
	}
	KT1_CHECK(known > 500 && shut > 500 && smaller > 20);
}

KT1_CASE("MOVE-REACH-WIDE-KEY", "ground open to a footprint is open to a smaller one of the same class, not to a larger or another") {
	const ReachKey k{2, 4, 6, 16, 24, false};
	KT1_CHECK(ReachCovers(k, k, 8));
	KT1_CHECK(ReachCovers(k, {2, 2, 4, 8, 16, false}, 8));
	KT1_CHECK(ReachCovers(k, {2, 3, 5, 12, 20, false}, 8));      // half a square over, half a square less to the edge
	KT1_CHECK(!ReachCovers(k, {2, 3, 5, 13, 20, false}, 8));
	KT1_CHECK(!ReachCovers(k, {2, 6, 4, 16, 16, false}, 8));     // turned: longer along x
	KT1_CHECK(!ReachCovers(k, {2, 4, 6, 20, 24, false}, 8));
	KT1_CHECK(!ReachCovers(k, {3, 4, 6, 16, 24, false}, 8));
	KT1_CHECK(!ReachCovers(k, {2, 4, 6, 16, 24, true}, 8));
	KT1_CHECK(!ReachCovers({2, 4, 6, 16, 24, true}, {2, 3, 6, 12, 24, true}, 8));   // the playable rectangle's edge, at another centre
	WideAreas wide;
	for (int i = 0; i < int(WideAreas::MOST) + 2; ++i) wide.Add(k, i, 100, {i}, {i});
	KT1_CHECK(wide.areas.size() == WideAreas::MOST && !wide.Holds(k, 1, 0, 8) && wide.Holds(k, 2, 0, 8));   // the oldest went
	wide.Prune([](const WideAreas::Area& a) { return a.since == 2; });
	KT1_CHECK(!wide.Holds(k, 2, 0, 8) && wide.Holds(k, 3, 0, 8));
}

KT1_CASE("MOVE-REACH-CELL-ORDER", "PTH-003 the approach offset cannot turn a centred click into a detour around an enclosure") {
	using namespace KT1::Core::Orders;
	// L19608 A/D/I: from the west, the goal-cell rest point is shifted towards
	// the south wall. Only the ordered centre gives the west stop the tie.
	const std::vector<GoalCellRecord> cells{{1354, 1356, 1352, 0, 1352}, {1882, 2244, 1880, 0, 2240}};
	GoalCellRecord click;
	KT1_CHECK(FindGoalCell(cells, 1354, 1356, GOAL_CELL_EPS, click));
	const auto west = ReachRank::At(1288, 1352, 1, click.x, click.z, 1224, 1352);
	const auto south = ReachRank::At(1352, 1416, 2, click.x, click.z, 1224, 1352);
	KT1_CHECK(west.Before(south));
	// J-LAND: opposite dry stops are 21 cells from the lake centre.
	KT1_CHECK(FindGoalCell(cells, 1882, 2244, GOAL_CELL_EPS, click));
	const auto near = ReachRank::At(1544, 2240, 1, click.x, click.z, 600, 2240);
	const auto far = ReachRank::At(2216, 2240, 2, click.x, click.z, 600, 2240);
	KT1_CHECK(near.Before(far));
	KT1_CHECK(!FindGoalCell(cells, 1880, 2240, GOAL_CELL_EPS, click));
}

KT1_CASE("MOVE-FERRY-THROUGH", "ferry-routes f: a ferrying transport passes a route point before its unload; its last order still stops") {
	using namespace KT1::Core::Orders;
	using Queue = std::vector<TravelCommand>;
	constexpr int move = 10, unloadUnits = 81, unloadUnit = 82;   // DESIGN: engine command ids
	for (const int unload: {unloadUnits, unloadUnit}) {
		KT1_CHECK(!SpeedThrough(Queue{{move}, {unload}}));          // a player's move then unload stops at the point
		KT1_CHECK(SpeedThrough(Queue{{move}, {unload}}, true));     // a ferry's route point does not
		KT1_CHECK(!SpeedThrough(Queue{{unload}, {move}}, true));    // the unload itself is no travel
	}
	KT1_CHECK(SpeedThrough(Queue{{move}, {move}}, true));
	KT1_CHECK(!SpeedThrough(Queue{{move}}, true));                  // the wait spot ends the route
	KT1_CHECK(!Ferrying(7) || ferryingHook != nullptr);
}

KT1_CASE("MOVE-THROUGH-QUEUE", "03-101: ground and hover carry speed across consecutive moves, including cut waypoints") {
	using namespace KT1::Core::Orders;
	using Queue = std::vector<TravelCommand>;
	constexpr int move = 10, patrol = 15, fight = 16, attack = 20, guard = 25;
	for (const int id: {move, patrol, fight, attack, guard, CUSTOM_WAYPOINT, CUSTOM_AMOVE}) {
		KT1_CHECK(SpeedThrough(Queue{{move}, {id}}));
		KT1_CHECK(SpeedThrough(Queue{{id}, {move}}));
	}
	KT1_CHECK(!SpeedThrough(Queue{}));
	KT1_CHECK(!SpeedThrough(Queue{{move}}));
	for (const int barrier: {0, 5, 40, 50, 90, -1}) {
		KT1_CHECK(!SpeedThrough(Queue{{move}, {barrier}, {move}}));
		KT1_CHECK(!SpeedThrough(Queue{{barrier}, {move}}));
	}
}

KT1_CASE("MOVE-THROUGH-LATE", "03-101/102: appending during braking cancels the final stop but preserves a gap queue or explicit stop") {
	KT1_CHECK(!ResumeTravel(true, false, false, false));
	KT1_CHECK(ResumeTravel(true, false, false, true));
	KT1_CHECK(!ResumeTravel(true, true, false, true));
	KT1_CHECK(!ResumeTravel(true, false, true, true));
	KT1_CHECK(!ResumeTravel(false, false, false, true));
}

KT1_CASE("MOVE-EXACT-START", "03-091: starting inside a discarded radius asks for the skipped path only if still outside the tighter one") {
	const auto shortMove = CheckTighterGoal(36, 4, true, false);
	KT1_CHECK(!shortMove.arrived && shortMove.requestPath);
	const auto alreadyRequested = CheckTighterGoal(36, 4, false, false);
	KT1_CHECK(!alreadyRequested.arrived && !alreadyRequested.requestPath);
	const auto raw = CheckTighterGoal(36, 4, true, true);
	KT1_CHECK(!raw.arrived && !raw.requestPath);
	const auto onRadius = CheckTighterGoal(16, 4, true, false);
	KT1_CHECK(onRadius.arrived && !onRadius.requestPath);
}

KT1_CASE("MOVE-SHORT", "OR1A-SHORT: a point in the next cell is driven to, however near; one in the unit's own cell is not") {
	KT1_CHECK(LeavesCell(1028, 1028, 1036, 1028, 8) && LeavesCell(1031, 1028, 1032, 1028, 8) && LeavesCell(1028, 1032, 1028, 1031, 8));
	KT1_CHECK(!LeavesCell(1024, 1024, 1031, 1031, 8));
	KT1_CHECK(LeavesCell(1, 1, -1, 1, 8) && GoalCellOf(-8, 8) == -1 && GoalCellOf(-9, 8) == -2);
	KT1_CHECK(ShortMoveRadius(64, 8, true, 8) == 4);    // one map unit
	KT1_CHECK(!CheckTighterGoal(64, ShortMoveRadius(64, 8, true, 8), true, false).arrived);
	KT1_CHECK(ShortMoveRadius(16, 8, true, 8) == 2);
	KT1_CHECK(ShortMoveRadius(1, 8, true, 8) == 1);
	KT1_CHECK(ShortMoveRadius(16, 8, false, 8) == 8);   // its own cell
	KT1_CHECK(ShortMoveRadius(65, 8, true, 8) == 8);    // a longer move ends as before
	KT1_CHECK(ShortMoveRadius(64, 80, true, 8) == 80);  // a build's reach
	KT1_CHECK(ShortMoveRadius(64, 1, true, 8) == 1);
}

KT1_CASE("MOVE-TURNS-TO-GOAL", "OR1A-SHORT: a turn on the spot towards a goal one map unit off is progress, an orbit is not") {
	float best = 0.0f;   // the goal is at its side
	int gains = 0;
	for (int deg = 87; deg >= 0; deg -= 3) {   // 90 degrees a second, 30 steps
		const float now = std::cos(static_cast<float>(deg) * 3.14159265f / 180.0f);
		if (!TurnsToGoal(best, now)) continue;
		best = now;
		++gains;
	}
	KT1_CHECK(gains >= 20 && best > 0.98f);
	KT1_CHECK(!TurnsToGoal(best, 1.0f) || best < 0.99f);
	KT1_CHECK(!TurnsToGoal(0.0f, 0.0f) && !TurnsToGoal(0.0f, 0.005f));   // round it, always at its side
	KT1_CHECK(!TurnsToGoal(0.5f, 0.2f));                                 // away from it
}

KT1_CASE("MOVE-HOVER-POINT", "03-103: crossing a waypoint reaches it exactly, even between command polls") {
	float remaining = 13;
	const float speed = 10;
	for (int tick = 0; tick < 5; ++tick) {
		remaining -= ReachHoverPoint(remaining, speed) ? remaining : speed;
		KT1_CHECK(remaining == (tick == 0 ? 3 : 0));
	}
	KT1_CHECK(!ReachHoverPoint(40, speed));
}

KT1_CASE("MOVE-BLOCKED-RESTART", "03-113: restart respects both the current speed cap and free room to the next stop") {
	KT1_CHECK(RestartStep(3, 6, 8) == 3);
	KT1_CHECK(RestartStep(3, 2, 8) == 2);
	KT1_CHECK(RestartStep(3, 6, 1) == 1);
	KT1_CHECK(RestartStep(3, 6, 0) == 0);
	KT1_CHECK(RestartStep(3, 6, -2) == 0);
}

KT1_CASE("MOVE-BRAKES-AHEAD", "MOV-003 R2: in the goal radius the last stop is the drive's own while its braking point is still ahead") {
	// elmos: 2 map units a second at brake 40 stop in 0.1237 map units; the goal radius is one
	const float stop = 0.99f;
	KT1_CHECK(BrakesAhead(true, 0.533f, stop, 2.136f));      // L21240: stopped here, it rested 0.1433 map units short
	KT1_CHECK(!BrakesAhead(true, 0.533f, stop, 0.98f));      // past the braking point
	KT1_CHECK(!BrakesAhead(false, 0.533f, stop, 2.136f));    // braking already, held or ordered to stop
	KT1_CHECK(!BrakesAhead(true, 0, 0, 2.136f));             // at rest inside the radius: arrived, as before
	KT1_CHECK(!BrakesAhead(true, 0.533f, stop, -3));         // an order that only needs to come within reach
}

// M27P: arrival in step 0; the command AI is asked in the arrival step and in every step of the coast after it; an order
// given in a step moves the unit in the next
KT1_RATE_CASE("MOVE-NEXT-LEG", "a queued move is under way in the tick after the arrival, a patrol's next leg a tick later, at both rates") {
	const int sps = testCase.StepsPerSecond(), tick = sps / 10;
	// the steps driven on the new leg, at the end of the n-th tick after the arrival
	const auto driven = [&](bool patrol, int ticks) {
		int steps = 0;
		bool ordered = false;
		for (int frame = 100; frame <= 100 + ticks * tick; ++frame) {
			steps += ordered;                                             // an order moves the unit from the next step on
			ordered |= !patrol || !PatrolLegWaits(100, frame, sps);
		}
		return steps;
	};
	KT1_CHECK_EQ(driven(false, 1), tick);       // PARITY: a whole tick's way in the first tick
	KT1_CHECK_EQ(driven(true, 1), 0);
	KT1_CHECK_EQ(driven(true, 2), tick);
	KT1_CHECK(!PatrolLegWaits(-1, 0, sps));     // no arrival yet
}
