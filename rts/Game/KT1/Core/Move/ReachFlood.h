/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 PTH-003: the best-first fill of the squares a footprint can reach, and the closed areas it found, shared by the units of one
// tracking pass (2,000 units shut in by buildings asked for the same area each on its own, L21439). No engine include.
#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <utility>
#include <vector>

#include "ReachGrid.h"

namespace KT1::Core::Move {

struct FloodResult {
	bool reached = false;   // a goal square was entered
	bool limited = false;   // maxSquares were expanded first
	int pushed = 1;         // squares entered, the start included
};

// From (ssx, ssz) the square nearest the goal is expanded next (squared distance, then the lower index). A diagonal step needs both
// squares beside it open. standable(x, z) answers for squares off the map too. visit(x, z, index, distSq) is told of every square
// entered, not of the start. seenGen: one number per square, below gen before the call; heap: empty.
template<class Standable, class Visit>
FloodResult BestFirstFlood(int W, int H, int maxSquares, int ssx, int ssz, bool seedFits, const ReachGoal& goal, std::uint32_t gen,
		std::vector<std::uint32_t>& seenGen, std::vector<std::pair<std::int64_t, int>>& heap, const Standable& standable, const Visit& visit) {
	using Item = std::pair<std::int64_t, int>;
	FloodResult r;
	r.reached = seedFits && goal.Contains(ssx, ssz);
	heap.push_back({goal.DistanceSq(ssx, ssz), ssz * W + ssx});
	seenGen[ssz * W + ssx] = gen;
	int expanded = 0;
	while (!heap.empty() && !r.reached) {
		if (expanded >= maxSquares) {
			r.limited = true;
			break;
		}
		std::pop_heap(heap.begin(), heap.end(), std::greater<Item>());
		const int ci = heap.back().second;
		heap.pop_back();
		expanded++;
		const int cx = ci % W;
		const int cz = ci / W;
		for (int dz = -1; dz <= 1 && !r.reached; dz++) {
			for (int dx = -1; dx <= 1; dx++) {
				if (dx == 0 && dz == 0)
					continue;
				const int nx = cx + dx;
				const int nz = cz + dz;
				if (nx < 0 || nz < 0 || nx >= W || nz >= H)
					continue;
				const int ni = nz * W + nx;
				if (seenGen[ni] == gen)
					continue;
				// a refused diagonal leaves the square unseen: it may still be entered straight (PTH-004-A)
				if (dx != 0 && dz != 0 && (!standable(cx + dx, cz) || !standable(cx, cz + dz)))
					continue;
				seenGen[ni] = gen;
				if (!standable(nx, nz))
					continue;
				const std::int64_t dSq = goal.DistanceSq(nx, nz);
				heap.push_back({dSq, ni});
				std::push_heap(heap.begin(), heap.end(), std::greater<Item>());
				r.pushed++;
				visit(nx, nz, ni, dSq);
				if (goal.Contains(nx, nz)) {
					r.reached = true;
					break;
				}
			}
		}
	}
	return r;
}

// everything the open squares depend on besides the map: two units with equal keys see the same squares open
struct ReachKey {
	int moveClass = -1;
	int spanX = 0, spanZ = 0;
	float marginX = 0, marginZ = 0;
	bool bounded = false;            // held inside the playable rectangle
	bool operator==(const ReachKey&) const = default;
};

// Whole areas: fills that ended without the goal and without the limit. The steps are the same both ways between open squares, so a
// unit on any square of an area has exactly that area as its own fill, whatever its goal. Good while no square opens or closes:
// the owner keeps it for one pass and clears it when it changes something.
class ReachRegions {
public:
	struct Region {
		ReachKey key;
		int x0 = 0, z0 = 0, w = 0, h = 0;
		std::vector<std::uint8_t> in;    // the bounding box, row by row
		std::vector<int> squares;        // map indices

		bool Has(int x, int z) const {
			return x >= x0 && z >= z0 && x < x0 + w && z < z0 + h && in[std::size_t(z - z0) * w + (x - x0)] != 0;
		}
	};

	static constexpr int SCAN_SHARE = 64;    // DESIGN: looking a square up in a known area is charged as 1/64 of filling it

	// the last question's start, and the closed area it ended in, if it did
	struct Last {
		bool fits = false;               // the unit fits on the square it starts from
		int margin = 0;                  // squares from an area's square to the farthest one that decides whether a neighbour is open
		int region = -1;                 // regions' index, for a shared area
		std::vector<int> squares;        // an area that is not shared
	};
	Last last;
	bool knownOnly = false;              // the question is given up where it would need a fill of its own
	const std::vector<int>& LastSquares() const { return last.region >= 0 ? regions[last.region].squares : last.squares; }
	int IndexOf(const Region* r) const { return int(r - regions.data()); }

	void Clear() { regions.clear(); last = {}; }
	std::size_t Size() const { return regions.size(); }

	void Add(const ReachKey& key, int W, const std::vector<int>& squares) {
		if (squares.empty())
			return;
		Region r;
		r.key = key;
		r.squares = squares;
		int x1 = squares[0] % W, z1 = squares[0] / W;
		r.x0 = x1;
		r.z0 = z1;
		for (const int i: squares) {
			r.x0 = std::min(r.x0, i % W);
			r.z0 = std::min(r.z0, i / W);
			x1 = std::max(x1, i % W);
			z1 = std::max(z1, i / W);
		}
		r.w = x1 - r.x0 + 1;
		r.h = z1 - r.z0 + 1;
		r.in.assign(std::size_t(r.w) * r.h, 0);
		for (const int i: squares)
			r.in[std::size_t(i / W - r.z0) * r.w + (i % W - r.x0)] = 1;
		regions.push_back(std::move(r));
	}

	// the area a unit standing on (sx, sz) is shut in, when its goal lies outside it; else nullptr: it has to fill for itself
	const Region* ShutIn(const ReachKey& key, int sx, int sz, int gx, int gz, int maxSquares) const {
		for (const Region& r: regions) {
			if (r.key == key && r.Has(sx, sz))
				return (!r.Has(gx, gz) && int(r.squares.size()) <= maxSquares) ? &r : nullptr;
		}
		return nullptr;
	}

	// the best square by rank(x, z), a ReachRank
	template<class Rank> static int Nearest(const Region& r, int W, const Rank& rank) {
		auto closest = rank(r.squares[0] % W, r.squares[0] / W);
		for (const int i: r.squares) {
			const auto candidate = rank(i % W, i / W);
			if (candidate.Before(closest))
				closest = candidate;
		}
		return closest.index;
	}

private:
	std::vector<Region> regions;
};

} // namespace KT1::Core::Move
