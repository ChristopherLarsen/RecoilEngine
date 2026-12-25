/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
#include "../KT1Test.h"
#include "Game/KT1/Core/Move/BlockLinks.h"
#include <algorithm>
#include <deque>
#include <vector>

KT1_CASE("MOVE-BLOCK-LINKS", "rr-052: a change works out again every link of the coarse path map whose way it lies on, and no other") {
	using namespace KT1::Core::Move;
	const auto side = [](int at, int first, int last) { return at < first? -1: (at > last? 1: 0); };

	// blocks 3..4 by 3..5 changed; every link of a map of 9 by 9 blocks, against its two blocks' rectangle
	const int x0 = 3, x1 = 4, z0 = 3, z1 = 5;
	for (int z = 0; z < 9; ++z) {
		for (int x = 0; x < 9; ++x) {
			const bool near = x >= x0 - 1 && x <= x1 + 1 && z >= z0 - 1 && z <= z1 + 1;
			for (int dir = 0; dir < 8; ++dir) {
				const int ox = x + LINK_STEPS[dir].x, oz = z + LINK_STEPS[dir].z;
				const bool touched = std::min(x, ox) <= x1 && std::max(x, ox) >= x0 && std::min(z, oz) <= z1 && std::max(z, oz) >= z0;
				const bool marked = near && ((LinksTouched(side(x, x0, x1), side(z, z0, z1)) >> dir) & 1) != 0;
				KT1_CHECK(marked == touched);
			}
		}
	}
	// L22675: a wall on the first column of a block. The way into it from the block before it, stored there as direction 0 (+x), was left as it was
	KT1_CHECK((LinksTouched(-1, 0) & 0x0f) == 0x03);   // +x and +x+z
	KT1_CHECK((LinksTouched(0, -1) & 0x0f) == 0x0e);   // +x+z, +z, -x+z
	KT1_CHECK((LinksTouched(1, 0) & 0x0f) == 0x08);    // -x+z
	KT1_CHECK(LinksTouched(0, 0) == 0xff);
}

KT1_CASE("MOVE-COARSE-WAITS", "rr-052: a coarse block is worked out only after every finer block its links are worked out from") {
	using namespace KT1::Core::Move;
	// a wall down a map of 32 by 32 finer blocks, 16 by 16 coarse ones; one finer block is done in an update and two coarse ones, as after the
	// slalom's walls (L22780)
	constexpr int F = 32, C = 16, R = 2;
	struct Pos { int x, z; };
	const auto run = [&](bool wait) {
		std::vector<int> pending(F * F, 0);
		std::deque<Pos> fine, coarse;
		for (int z = 10; z < 22; ++z) for (int x = 8; x < 11; ++x) { fine.push_back({x, z}); pending[z * F + x] = 1; }
		for (int z = 5; z < 11; ++z) for (int x = 3; x < 7; ++x) coarse.push_back({x, z});
		const auto waiting = [&](int x, int z) { return pending[z * F + x] != 0; };
		const auto due = [&](const Pos& p) { return CoarseDue(p.x, p.z, R, F, F, waiting); };
		int early = 0, updates = 0;
		for (; !coarse.empty() && updates < 1000; ++updates) {
			if (!fine.empty()) { pending[fine.front().z * F + fine.front().x] = 0; fine.pop_front(); }
			std::size_t looks = std::min(coarse.size(), COARSE_LOOKS);
			for (int n = 0; n < 2 && !coarse.empty(); ++n) {
				if (wait && !NextDue(coarse, looks, due)) break;
				early += !due(coarse.front());
				coarse.pop_front();
			}
		}
		KT1_CHECK(coarse.empty());
		KT1_CHECK(updates <= 36 + 12);   // all done soon after the finer ones
		return early;
	};
	KT1_CHECK(run(false) > 0);   // the fault
	KT1_CHECK(run(true) == 0);

	const auto none = [](int, int) { return false; };
	const auto all = [](int, int) { return true; };
	KT1_CHECK(CoarseDue(0, 0, R, F, F, none) && CoarseDue(C - 1, C - 1, R, F, F, none));
	KT1_CHECK(!CoarseDue(0, 0, R, F, F, all));
	KT1_CHECK(!CoarseDue(4, 4, R, F, F, [](int x, int z) { return x == 11 && z == 6; }));   // the far column of the block beside it
	KT1_CHECK(CoarseDue(4, 4, R, F, F, [](int x, int z) { return x == 12 && z == 6; }));    // one past it

	// a block still waiting holds back no other, and one update looks at no more than it may
	std::deque<Pos> queue = {{1, 0}, {2, 0}, {3, 0}};
	std::size_t looks = 3;
	KT1_CHECK(NextDue(queue, looks, [](const Pos& p) { return p.x == 3; }));
	KT1_CHECK(queue.front().x == 3 && queue.size() == 3 && looks == 0);
	looks = 3;
	KT1_CHECK(!NextDue(queue, looks, [](const Pos&) { return false; }));
	KT1_CHECK(queue.size() == 3 && looks == 0);
}

KT1_CASE("MOVE-LINKS-FOLLOW", "PTH-001-G: the costs of the path map go by the ground alone, not by the order its blocks were worked out in") {
	using namespace KT1::Core::Move;
	// a map of 12 by 12 blocks. Each block's reference square goes by its ground; a link's cost by the squares and the ground of its two blocks
	constexpr int W = 12;
	const auto at = [](int x, int z) { return z * W + x; };
	const auto cost = [](int sa, int sb, int ga, int gb) { return 1 + sa * 7 + sb * 131 + ga * 1009 + gb * 10007; };
	const auto square = [](int ground) { return ground % 3; };
	const auto wrong = [&](bool follow, int step, std::uint8_t stored) {
		std::vector<int> ground(W * W, 0), sq(W * W, 0), links(W * W * 8, 0);
		std::vector<std::uint8_t> flags(W * W, 0);
		std::deque<int> queue;
		const auto each = [&](const auto& use) {
			for (int z = 0; z < W; ++z) for (int x = 0; x < W; ++x) for (int d = 0; d < 8; ++d) {
				const int ox = x + LINK_STEPS[d].x, oz = z + LINK_STEPS[d].z;
				if (((stored >> d) & 1) != 0 && ox >= 0 && oz >= 0 && ox < W && oz < W) use(at(x, z), at(ox, oz), d);
			}
		};
		each([&](int a, int b, int d) { links[a * 8 + d] = cost(sq[a], sq[b], ground[a], ground[b]); });
		const auto mark = [&](int x, int z, std::uint8_t bits) {
			if (bits == 0) return;
			if (flags[at(x, z)] == 0) queue.push_back(at(x, z));
			flags[at(x, z)] |= bits;
		};
		const auto update = [&]() {
			if (queue.empty()) return;
			const int a = queue.front();
			queue.pop_front();
			const int before = sq[a];
			sq[a] = square(ground[a]);
			each([&](int from, int b, int d) { if (from == a && ((flags[a] >> d) & 1) != 0) links[a * 8 + d] = cost(sq[a], sq[b], ground[a], ground[b]); });
			flags[a] = 0;
			if (follow && sq[a] != before)
				LinksTo(a % W, a / W, W, W, stored, [&](int x, int z) { return at(x, z) == a; }, mark);
		};
		// ground changes block by block in different orders, with an update between any two; then the queue runs out
		for (int n = 0; n < 60; ++n) {
			const int c = (n * step) % (W * W), cx = c % W, cz = c / W;
			ground[c] = (ground[c] + 1 + n % 4) % 5;
			for (int z = std::min(W - 1, cz + 1); z >= std::max(0, cz - 1); --z) for (int x = std::min(W - 1, cx + 1); x >= std::max(0, cx - 1); --x)
				mark(x, z, LinksTouched(x - cx, z - cz) & stored);
			update();
		}
		int updates = 0;
		for (; !queue.empty() && updates < 5000; ++updates) update();
		KT1_CHECK(queue.empty());   // marks from marks die out
		int off = 0;
		each([&](int a, int b, int d) { off += links[a * 8 + d] != cost(square(ground[a]), square(ground[b]), ground[a], ground[b]); });
		return off;
	};
	int stock = 0;
	for (const std::uint8_t stored: {std::uint8_t(0x0f), std::uint8_t(0xff)}) {
		for (const int step: {1, 5, 7, 13, 29, 143}) {
			stock += wrong(false, step, stored);
			KT1_CHECK(wrong(true, step, stored) == 0);
		}
	}
	KT1_CHECK(stock > 0);   // the fault
}
