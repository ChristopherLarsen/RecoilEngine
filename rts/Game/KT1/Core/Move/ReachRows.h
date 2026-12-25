/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 PTH-003: the best-first fill of ReachFlood.h for less time: the same squares, entered in the same order. The map is kept as rows of
// bits, so an expanded square reads its eight neighbours at once, and most of them were entered long ago; the queue sorts only
// the squares nearest the goal and leaves the others in rings. No engine include.
#pragma once

#include <algorithm>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <vector>

#include "ReachFlood.h"

namespace KT1::Core::Move {

// The same order as a heap of ReachHeap keys. The heap holds every square up to the ring being worked on; a square farther out waits,
// unsorted, in its ring until the heap is empty
class ReachRings {
public:
	static constexpr int RING_BITS = 2;          // DESIGN: 4 squared squares a ring, the quickest with 1 in the bench (0 to 6 tried, 2026-12-25)

	void Begin(std::int64_t mostDistSq) {
		const std::size_t rings = std::size_t(mostDistSq >> RING_BITS) + 1;
		if (first.size() < rings)
			first.resize(rings);
		waits.assign(rings / 64 + 1, 0);
		heap.clear();
		pool.clear();
		now = -1;
	}

	void Push(std::int64_t distSq, int index) {
		const std::uint64_t key = ReachHeap::Key(distSq, index);
		const std::int64_t ring = distSq >> RING_BITS;
		if (ring <= now) {
			ReachHeap::Push(heap, key);
			return;
		}
		std::uint64_t& word = waits[std::size_t(ring) / 64];
		const std::uint64_t bit = std::uint64_t{1} << (ring % 64);
		pool.push_back({key, (word & bit) != 0 ? first[ring] : -1});
		first[ring] = int(pool.size()) - 1;
		word |= bit;
	}

	// the least index of the squares nearest the goal; -1: none left
	int Pop() {
		if (heap.empty() && !NextRing())
			return -1;
		return ReachHeap::IndexOf(ReachHeap::Pop(heap));
	}
	bool Empty() { return heap.empty() && !NextRing(); }

private:
	struct Waiting { std::uint64_t key; int next; };

	bool NextRing() {
		std::size_t w = std::size_t(now + 1) / 64;
		if (w >= waits.size())
			return false;
		std::uint64_t word = waits[w] & (~std::uint64_t{0} << ((now + 1) % 64));
		while (word == 0) {
			if (++w >= waits.size())
				return false;
			word = waits[w];
		}
		now = std::int64_t(w) * 64 + std::countr_zero(word);
		waits[w] &= ~(std::uint64_t{1} << (now % 64));
		for (int i = first[now]; i >= 0; i = pool[i].next)
			ReachHeap::Push(heap, pool[i].key);
		return true;
	}

	std::vector<std::uint64_t> heap, waits;      // waits: one bit a ring
	std::vector<int> first;                      // by ring: its last square in the pool, where waits says there is one
	std::vector<Waiting> pool;
	std::int64_t now = -1;                       // the heap holds the rings up to this one
};

// Three bits a map square: known (looked up in this fill), open (the footprint stands there), fresh (open and not entered yet)
class ReachRows {
public:
	static constexpr int SIDE = 32;              // squares in a word; a tile of ReachTiles is one word wide, so threads never share one
	static constexpr std::uint32_t ALL = 0x1FF;  // a square and the eight round it, row by row

	ReachRings rings;

	void Begin(int mapW, int mapH) {
		if (mapW != W || mapH != H) {
			W = mapW;
			H = mapH;
			stride = (W + SIDE - 1) / SIDE + 2;
			const std::size_t words = std::size_t(stride) * (H + 2);
			known.assign(words, ~std::uint32_t{0});   // round the map everything is known and closed
			open.assign(words, 0);
			fresh.assign(words, 0);
			z0 = 0;
			z1 = H - 1;
		}
		for (int z = z0; z <= z1; z++) {
			const std::size_t row = At(0, z);
			std::fill_n(known.begin() + row, stride - 2, 0);
			std::fill_n(open.begin() + row, stride - 2, 0);
			std::fill_n(fresh.begin() + row, stride - 2, 0);
			if (W % SIDE != 0)
				known[row + stride - 3] = ~std::uint32_t{0} << (W % SIDE);
		}
		z0 = H;
		z1 = -1;
	}

	// rows about to be written, told before the threads start
	void Touch(int from, int to) { z0 = std::min(z0, from); z1 = std::max(z1, to); }

	bool Known(int x, int z) const { return (known[At(x, z)] >> (x % SIDE) & 1) != 0; }
	bool Open(int x, int z) const { return (open[At(x, z)] >> (x % SIDE) & 1) != 0; }

	void Learn(int x, int z, bool stands) {
		Touch(z, z);
		LearnRow(x, z, std::uint32_t{1} << (x % SIDE), stands ? ~std::uint32_t{0} : 0);
	}
	// the squares of `mask` in the word that holds x: open where `stands` says so. What was known stays
	void LearnRow(int x, int z, std::uint32_t mask, std::uint32_t stands) {
		const std::size_t i = At(x, z);
		mask &= ~known[i];
		known[i] |= mask;
		open[i] |= stands & mask;
		fresh[i] |= stands & mask;
	}
	void Enter(int x, int z) { fresh[At(x, z)] &= ~(std::uint32_t{1} << (x % SIDE)); }

	std::uint32_t KnownRound(int x, int z) const { return Round(known, x, z); }
	std::uint32_t FreshRound(int x, int z) const { return Round(fresh, x, z); }
	std::uint32_t OpenRound(int x, int z) const { return Round(open, x, z); }

private:
	std::size_t At(int x, int z) const { return std::size_t(z + 1) * stride + 1 + x / SIDE; }
	std::uint32_t Round(const std::vector<std::uint32_t>& bits, int x, int z) const {
		const int left = x + SIDE - 1;           // the column before x, counted from the word before the map
		const std::uint32_t* row = bits.data() + std::size_t(z) * stride + left / SIDE;
		const int shift = left % SIDE;
		std::uint32_t r = 0;
		for (int i = 0; i < 3; i++, row += stride)
			r |= (std::uint32_t((row[0] | std::uint64_t{row[1]} << 32) >> shift) & 7) << (3 * i);
		return r;
	}

	std::vector<std::uint32_t> known, open, fresh;
	int W = 0, H = 0, stride = 0;
	int z0 = 0, z1 = -1;                         // rows written since Begin
};

// A tile's squares, a row at a time: a footprint of fx by fz stands where FootprintStands says. square(x, z): a ReachSquare, on the map
// only. fitsX(sx), fitsZ(sz): what a footprint's place needs besides, each axis alone. ask(sx, sz): the full test
template<class Square, class FitsX, class FitsZ, class Ask>
void LearnTile(ReachRows& rows, int W, int H, int tx, int tz, int fx, int fz, const Square& square, const FitsX& fitsX, const FitsZ& fitsZ, const Ask& ask) {
	constexpr int SIDE = ReachRows::SIDE, DEEP = 32;   // DESIGN: larger footprints go square by square; there are none
	const int xEnd = std::min(tx + SIDE, W), zEnd = std::min(tz + SIDE, H);
	const std::uint32_t mask = xEnd - tx == SIDE ? ~std::uint32_t{0} : (std::uint32_t{1} << (xEnd - tx)) - 1;
	std::uint32_t across = 0;
	for (int x = tx; x < xEnd; x++)
		across |= std::uint32_t(fitsX(x)) << (x - tx);
	if (fx > DEEP || fz > DEEP) {
		for (int z = tz; z < zEnd; z++) {
			std::uint32_t stands = 0;
			for (int x = tx; x < xEnd; x++)
				stands |= std::uint32_t((across >> (x - tx) & 1) != 0 && fitsZ(z)
					&& FootprintStands(W, H, x - (fx >> 1), z - (fz >> 1), fx, fz, square, [&] { return ask(x, z); })) << (x - tx);
			rows.LearnRow(tx, z, mask, stands);
		}
		return;
	}
	// bit c of a row: whether a footprint from column tx - fx / 2 + c has a closed square in it, or one that asks
	std::uint32_t closed[SIDE + DEEP], asks[SIDE + DEEP];
	const int left = tx - (fx >> 1), top = tz - (fz >> 1), deep = zEnd - tz + fz - 1, wide = xEnd - tx + fx - 1;
	for (int r = 0; r < deep; r++) {
		const int z = top + r;
		std::uint64_t shut = ~std::uint64_t{0}, some = 0;
		if (z >= 0 && z < H) {
			shut = 0;
			for (int c = 0; c < wide; c++) {
				const int x = left + c;
				const ReachSquare s = (x < 0 || x >= W) ? ReachSquare::Closed : square(x, z);
				shut |= std::uint64_t(s == ReachSquare::Closed) << c;
				some |= std::uint64_t(s == ReachSquare::Ask) << c;
			}
		}
		std::uint64_t shutAny = 0, someAny = 0;
		for (int k = 0; k < fx; k++) {
			shutAny |= shut >> k;
			someAny |= some >> k;
		}
		closed[r] = std::uint32_t(shutAny);
		asks[r] = std::uint32_t(someAny);
	}
	for (int z = tz; z < zEnd; z++) {
		std::uint32_t shut = 0, some = 0;
		for (int k = 0; k < fz; k++) {
			shut |= closed[z - tz + k];
			some |= asks[z - tz + k];
		}
		std::uint32_t stands = fitsZ(z) ? across & mask & ~shut : 0;
		for (std::uint32_t left32 = stands & some; left32 != 0; left32 &= left32 - 1) {
			const int c = std::countr_zero(left32);
			if (!ask(tx + c, z))
				stands &= ~(std::uint32_t{1} << c);
		}
		rows.LearnRow(tx, z, mask, stands);
	}
}

// BestFirstFlood over rows: the same steps, order and result. know(x, z): makes a square known; asked only for squares on the map.
// rows: begun, its rings too
template<class Know, class Visit>
FloodResult BestFirstRows(int W, int maxSquares, int ssx, int ssz, bool seedFits, const ReachGoal& goal, ReachRows& rows, const Know& know, const Visit& visit) {
	// by which of the squares above, left, right and below are open: the neighbours a step may go to (a diagonal needs both beside it)
	static constexpr auto STEPS = [] {
		struct { std::uint32_t of[16]; } t{};
		for (std::uint32_t i = 0; i < 16; i++) {
			const bool up = i & 1, before = i & 2, after = i & 4, down = i & 8;
			t.of[i] = 0b010101010u | std::uint32_t(up && before) | std::uint32_t(up && after) << 2 | std::uint32_t(down && before) << 6 | std::uint32_t(down && after) << 8;
		}
		return t;
	}();
	FloodResult r;
	r.reached = seedFits && goal.Contains(ssx, ssz);
	if (!rows.Known(ssx, ssz))
		know(ssx, ssz);
	rows.Enter(ssx, ssz);
	rows.rings.Push(goal.DistanceSq(ssx, ssz), ssz * W + ssx);
	int expanded = 0;
	while (!r.reached && !rows.rings.Empty()) {
		if (expanded >= maxSquares) {
			r.limited = true;
			break;
		}
		const int ci = rows.rings.Pop();
		expanded++;
		const int cx = ci % W, cz = ci / W;
		for (std::uint32_t unknown = ~rows.KnownRound(cx, cz) & ReachRows::ALL; unknown != 0; unknown = ~rows.KnownRound(cx, cz) & ReachRows::ALL) {
			const int b = std::countr_zero(unknown);
			know(cx + b % 3 - 1, cz + b / 3 - 1);
		}
		std::uint32_t next = rows.FreshRound(cx, cz);
		if (next == 0)
			continue;
		const std::uint32_t open = rows.OpenRound(cx, cz);
		next &= STEPS.of[(open >> 1 & 1) | (open >> 2 & 2) | (open >> 3 & 4) | (open >> 4 & 8)];
		for (; next != 0; next &= next - 1) {
			const int b = std::countr_zero(next);
			const int nx = cx + b % 3 - 1, nz = cz + b / 3 - 1, ni = nz * W + nx;
			rows.Enter(nx, nz);
			const std::int64_t dSq = goal.DistanceSq(nx, nz);
			rows.rings.Push(dSq, ni);
			r.pushed++;
			visit(nx, nz, ni, dSq);
			if (goal.Contains(nx, nz)) {
				r.reached = true;
				break;
			}
		}
	}
	return r;
}

} // namespace KT1::Core::Move
