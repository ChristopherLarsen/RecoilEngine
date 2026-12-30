/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 PTH-003: goals a unit surely cannot reach, found from the goal's side. A fill toward one runs to its limit (65,536 squares, 4 ms) without an
// answer, however small the place it lies in. Here: the footprint cannot stand there, or the area round it closes without touching the
// unit's square. One area answers for every goal in it. The steps are the same both ways between open squares (ReachRegions). No engine include.
#pragma once

#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <vector>

namespace KT1::Core::Move {

class ReachPockets {
public:
	// another unit, or something changed: nothing is known
	void Clear() { known = false; }

	// true: no fill from (sx, sz) reaches (gx, gz). false: it has to be filled. opens(x, z): the footprint stands there.
	// fill(visit): the fill from the goal toward the start (its FloodResult), told of every square it enters but its first
	template<class Opens, class Fill>
	bool Shut(int W, int H, int sx, int sz, int gx, int gz, const Opens& opens, const Fill& fill) {
		if (gx == sx && gz == sz)
			return false;
		if (!opens(gx, gz))
			return true;
		Begin(std::size_t(W) * H);
		const std::size_t goal = std::size_t(gz) * W + gx;
		if (const std::uint32_t m = mark[goal]; m / STATES == gen)
			return m % STATES == SHUT;
		squares.assign(1, int(goal));
		const auto r = fill([&](int i) { squares.push_back(i); });
		bool shut = !r.reached && !r.limited;
		for (std::size_t i = 0; shut && i < squares.size(); i++)   // the start may be a square the footprint does not fit: it still leaves it
			shut = std::abs(squares[i] % W - sx) > 1 || std::abs(squares[i] / W - sz) > 1;
		for (const int i: squares)
			mark[i] = gen * STATES + (shut ? SHUT : JOINED);
		return shut;
	}

private:
	static constexpr std::uint32_t STATES = 2, JOINED = 0, SHUT = 1;

	void Begin(std::size_t size) {
		if (known && mark.size() == size)
			return;
		if (mark.size() != size || ++gen == ~std::uint32_t(0) / STATES) {
			mark.assign(size, 0);
			gen = 1;
		}
		known = true;
	}

	std::vector<std::uint32_t> mark;             // by square: gen * STATES + the state
	std::vector<int> squares;
	std::uint32_t gen = 0;
	bool known = false;
};

} // namespace KT1::Core::Move
