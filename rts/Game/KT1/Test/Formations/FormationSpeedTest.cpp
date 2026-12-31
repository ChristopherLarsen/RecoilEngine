/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Formations speed cases: the faster Formations::Move helpers give the result of the code they replaced.
//  - AssignedGrid::IsFree against the old linear PosIsFree (and the whole spiral FindFreeSlot over each), for 1, 50, 500
//    and 2,000 units, tight clusters and spread-out orders, mixed sizes and layers, and the non-finite edge cases.
//  - MakePlan's id dedup (a hash set now) against a test-owned copy of the old pairwise scan, for 1, 50, 500 and 2,000
//    units and mixed groups: the same slots in the same order.
// Everything here is integer-seeded and engine-free; nothing is timed.

#include <cmath>
#include <cstdint>
#include <limits>
#include <string>
#include <vector>

#include "Game/KT1/Core/Formations/FormationLayout.h"
#include "Game/KT1/Core/Formations/StandMemory.h"
#include "Game/KT1/Test/KT1Test.h"

using namespace KT1::Core::Formations;

namespace {

constexpr Num MU = 8;

// the same generator everywhere, so a failure repeats
struct Lcg {
	uint32_t s;
	explicit Lcg(uint32_t seed) : s(seed) {}
	uint32_t Next() {
		s = s * 1664525u + 1013904223u;
		return s >> 8;
	}
	int32_t Below(int32_t n) { return static_cast<int32_t>(Next() % static_cast<uint32_t>(n)); }
};

// the old PosIsFree, kept here word for word: the oracle
bool OldPosIsFree(const std::vector<AssignedSlot>& assigned, Num x, Num z, Num sizeMu, Num mu, bool fly) {
	for (const AssignedSlot& s: assigned) {
		if (s.fly != fly) continue;
		const Num spacing = (sizeMu > s.sizeMu ? sizeMu : s.sizeMu) * mu;
		if (spacing > std::fabs(x - s.x)) {
			if (spacing > std::fabs(z - s.z)) return false;
		}
	}
	return true;
}

// one Formations::Move slot loop over n requested places, with the old scan and with the grid side by side; every
// request goes through FindFreeSlot (the blocked-slot fallback) and every found place is assigned to both
// spread: map units the requests are scattered over (1: all on one spot); returns the number of places compared
int32_t RunSpiral(int32_t n, int32_t spread, uint32_t seed, bool mixedLayers, bool& same) {
	Lcg rng(seed);
	std::vector<AssignedSlot> old;
	AssignedGrid grid(MU * 4);
	int32_t compared = 0;
	for (int32_t i = 0; i < n; ++i) {
		const Num reqX = static_cast<Num>(rng.Below(spread * 2 + 1) - spread) * MU + static_cast<Num>(rng.Below(4)) * 0.5f;
		const Num reqZ = static_cast<Num>(rng.Below(spread * 2 + 1) - spread) * MU - static_cast<Num>(rng.Below(4)) * 0.25f;
		const Num sizeMu = static_cast<Num>(1 + rng.Below(6));
		const bool fly = mixedLayers && rng.Below(4) == 0;
		Num ox = 0, oz = 0, gx = 0, gz = 0;
		const bool fo = FindFreeSlot(reqX, reqZ, MU, [&](Num x, Num z) { return OldPosIsFree(old, x, z, sizeMu, MU, fly); }, ox, oz);
		const bool fg = FindFreeSlot(reqX, reqZ, MU, [&](Num x, Num z) { return grid.IsFree(x, z, sizeMu, MU, fly); }, gx, gz);
		if (fo != fg || (fo && (ox != gx || oz != gz))) same = false;
		if (fo) {
			old.push_back({ox, oz, sizeMu, fly});
			grid.Add({ox, oz, sizeMu, fly});
		}
		++compared;
	}
	if (grid.Size() != old.size()) same = false;
	return compared;
}

void SpiralCase(KT1::Test::Case& testCase, int32_t n, int32_t spread, bool mixedLayers) {
	bool same = true;
	const int32_t compared = RunSpiral(n, spread, 12345u + static_cast<uint32_t>(n * 31 + spread), mixedLayers, same);
	KT1_CHECK_EQ(compared, n);
	KT1_CHECK_MSG(same, "grid spiral differs from the linear scan, n=" + std::to_string(n) + " spread=" + std::to_string(spread));
}

// random single queries over a fixed set: plain boolean equality with the old scan and with PosIsFree
void QueryCase(KT1::Test::Case& testCase, int32_t n, uint32_t seed) {
	Lcg rng(seed);
	std::vector<AssignedSlot> set;
	AssignedGrid grid(MU * 4);
	bool same = true;
	for (int32_t i = 0; i < n; ++i) {
		AssignedSlot s;
		s.x = static_cast<Num>(rng.Below(801) - 400) * 2.5f;
		s.z = static_cast<Num>(rng.Below(801) - 400) * 2.5f;
		s.sizeMu = static_cast<Num>(1 + rng.Below(6)) * (rng.Below(3) == 0 ? 0.5f : 1.0f);
		s.fly = rng.Below(5) == 0;
		set.push_back(s);
		grid.Add(s);
		if (i % 7 == 0 || i == n - 1) {   // interleave: a query after some adds, as the move loop does
			for (int32_t q = 0; q < 12; ++q) {
				const Num x = static_cast<Num>(rng.Below(841) - 420) * 2.5f;
				const Num z = static_cast<Num>(rng.Below(841) - 420) * 2.5f;
				const Num sz = static_cast<Num>(1 + rng.Below(6));
				const bool fly = rng.Below(5) == 0;
				const bool want = OldPosIsFree(set, x, z, sz, MU, fly);
				if (grid.IsFree(x, z, sz, MU, fly) != want) same = false;
				if (PosIsFree(set, x, z, sz, MU, fly) != want) same = false;
			}
		}
	}
	KT1_CHECK_MSG(same, "grid IsFree differs from PosIsFree, n=" + std::to_string(n));
	KT1_CHECK_EQ(grid.Size(), static_cast<size_t>(n));
}

} // namespace

KT1_CASE("FRM-SPEED-GRID-1", "AssignedGrid: one unit; empty set free; the same answer as PosIsFree") {
	AssignedGrid grid(MU * 4);
	KT1_CHECK(grid.IsFree(0, 0, 3, MU, false));
	KT1_CHECK_EQ(grid.Size(), static_cast<size_t>(0));
	grid.Add({0, 0, 3, false});
	const std::vector<AssignedSlot> one{{0, 0, 3, false}};
	// strict on both axes: 3 map units = 24 elmos; exactly 24 away is free, 23.99 is not
	KT1_CHECK(grid.IsFree(24, 0, 3, MU, false) == OldPosIsFree(one, 24, 0, 3, MU, false));
	KT1_CHECK(grid.IsFree(24, 0, 3, MU, false));
	KT1_CHECK(!grid.IsFree(23.5f, 0, 3, MU, false));
	KT1_CHECK(!grid.IsFree(23.5f, 23.5f, 3, MU, false));
	KT1_CHECK(grid.IsFree(23.5f, 24, 3, MU, false));
	KT1_CHECK(grid.IsFree(0, 0, 3, MU, true));   // another layer never blocks
	KT1_CHECK(!grid.IsFree(0, 0, 1, MU, false));
	// the wider of the two sizes counts
	KT1_CHECK(!grid.IsFree(39, 0, 5, MU, false));   // 5 map units = 40
	KT1_CHECK(grid.IsFree(40, 0, 5, MU, false));
}

KT1_CASE("FRM-SPEED-GRID-QUERY", "AssignedGrid::IsFree equals PosIsFree for random queries over 1, 50, 500, 2000 slots") {
	for (const int32_t n: {1, 50, 500, 2000}) QueryCase(testCase, n, 777u + static_cast<uint32_t>(n));
}

KT1_CASE("FRM-SPEED-GRID-SPIRAL", "FindFreeSlot over the grid gives the places of the linear scan, 1, 50, 500, 2000 units") {
	SpiralCase(testCase, 1, 1, false);
	SpiralCase(testCase, 50, 1, false);     // all on one spot: the longest spirals
	SpiralCase(testCase, 50, 12, true);
	SpiralCase(testCase, 500, 1, false);
	SpiralCase(testCase, 500, 40, true);    // mixed ground and air
	SpiralCase(testCase, 2000, 150, false);  // spread over 301 x 301 map units
	SpiralCase(testCase, 2000, 200, true);
}

KT1_CASE("FRM-SPEED-GRID-EDGE", "AssignedGrid: non-finite places and sizes, huge sizes, far places, zero and negative values") {
	const Num nan = std::numeric_limits<Num>::quiet_NaN();
	const Num inf = std::numeric_limits<Num>::infinity();
	std::vector<AssignedSlot> set;
	AssignedGrid grid(MU * 4);
	const auto add = [&](AssignedSlot s) {
		set.push_back(s);
		grid.Add(s);
	};
	add({10, 10, 2, false});
	add({-5000, 7000, 3, false});
	add({1e12f, -1e12f, 2, false});
	add({nan, 10, 2, false});
	add({50, inf, 2, false});
	add({60, 60, nan, false});
	add({200, 200, 0, false});
	add({300, -300, -4, false});
	add({-300, 300, 2, true});
	bool same = true;
	const Num probes[] = {0, 10, 11, -5000, 7000, 1e12f, -1e12f, 200, 300, -300, 50, 60, 1e30f, -1e30f, nan, inf, -inf};
	for (const Num x: probes) {
		for (const Num z: probes) {
			for (const Num sz: {static_cast<Num>(0), static_cast<Num>(1), static_cast<Num>(6), static_cast<Num>(-2), static_cast<Num>(1e6), nan, inf}) {
				for (const bool fly: {false, true}) {
					for (const Num mu: {MU, static_cast<Num>(0), static_cast<Num>(-8), static_cast<Num>(0.001f)}) {
						if (grid.IsFree(x, z, sz, mu, fly) != OldPosIsFree(set, x, z, sz, mu, fly)) same = false;
					}
				}
			}
		}
	}
	KT1_CHECK_MSG(same, "grid IsFree differs from the linear scan on an edge input");
}

namespace {

Member Unit(UnitId id, Role role, int32_t def, Num x, Num z) {
	Member m;
	m.id = id;
	m.role = role;
	m.def = def;
	m.footprint = 1;
	m.speed = 50;
	m.x = x;
	m.z = z;
	return m;
}

// the shape of one mixed group: front, artillery, support, missile, shield, anti-air, intel, fliers, water, subs
Member Mixed(UnitId id, Lcg& rng) {
	const int32_t k = rng.Below(12);
	Member m = Unit(id, k < 4 ? Role::Front : (k < 6 ? Role::Artillery : Role::Support), 1 + rng.Below(9),
	                static_cast<Num>(rng.Below(2000)), static_cast<Num>(rng.Below(2000)));
	m.footprint = static_cast<Num>(1 + rng.Below(4));
	m.speed = static_cast<Num>(30 + rng.Below(60));
	if (k == 6) m.missile = true;
	if (k == 7) m.shield = true;
	if (k == 8) m.antiAir = true;
	if (k == 9) m.intel = true;
	if (k == 10) m.fly = true;
	if (k == 11) { m.water = true; m.sub = rng.Below(2) == 0; }
	m.cat = CategoryOf(m);
	return m;
}

LayoutValues Sf1() {
	LayoutValues F;
	F.spacingExtra = 3;
	F.blockWidth = 3;
	F.singleKindRankMax = 5;
	return F;
}
int32_t Sf1Width(int32_t n) {
	const int32_t w = n <= 5 ? n : (n <= 14 ? 7 : 9);
	return w < n ? w : n;
}

// the old MakePlan's id scan, word for word, to build the list the old code would have planned
std::vector<Member> OldDedup(const std::vector<Member>& members) {
	std::vector<Member> list;
	for (const Member& m: members) {
		bool seen = false;
		for (const Member& l: list) seen = seen || l.id == m.id;
		if (seen) continue;
		list.push_back(m);
	}
	return list;
}

bool SamePlan(const Plan& a, const Plan& b) {
	return a.type == b.type && a.kind == b.kind && a.fx == b.fx && a.fz == b.fz && a.rx == b.rx && a.rz == b.rz
	       && a.slot == b.slot && a.slots == b.slots;
}

// n members with ids in a shuffled order, plus a copy of some of them listed again later with other values (the first
// listing must win)
std::vector<Member> Group(int32_t n, bool mixed, uint32_t seed) {
	Lcg rng(seed);
	std::vector<Member> v;
	for (int32_t i = 0; i < n; ++i) {
		const UnitId id = static_cast<UnitId>(1 + ((i * 7919) % (n * 2 + 1)));   // distinct: 7919 is prime and n*2+1 > n
		v.push_back(mixed ? Mixed(id, rng) : Unit(id, Role::Front, 1, static_cast<Num>(i), 0));
	}
	const int32_t dups = n / 3;
	for (int32_t d = 0; d < dups; ++d) {
		Member c = v[static_cast<size_t>(rng.Below(n))];
		c.def = 99;   // a later listing differs: dedup must keep the first one
		c.role = Role::Artillery;
		c.fly = !c.fly;
		c.footprint = 5;
		v.push_back(c);
	}
	return v;
}

void PlanCase(KT1::Test::Case& testCase, int32_t n, bool mixed, Num kind) {
	const std::vector<Member> withDups = Group(n, mixed, 4242u + static_cast<uint32_t>(n));
	const std::vector<Member> plain = OldDedup(withDups);
	KT1_CHECK_MSG(plain.size() <= withDups.size(), "dedup");
	const PlanOrder o{500, 600, 0.6f, 0.8f, kind, 8};
	Plan fresh, reference;
	MakePlan(withDups, o, Sf1(), Sf1Width, fresh);     // the new hash-set dedup inside
	MakePlan(plain, o, Sf1(), Sf1Width, reference);    // nothing left to dedup: the old list
	KT1_CHECK_MSG(SamePlan(fresh, reference), "plan differs, n=" + std::to_string(n) + (mixed ? " mixed" : " plain"));
	KT1_CHECK_EQ(fresh.slots.size(), plain.size());
	for (size_t i = 1; i < fresh.slots.size(); ++i)   // slots in id order
		KT1_CHECK(fresh.slots[i - 1].id < fresh.slots[i].id);
}

} // namespace

KT1_CASE("FRM-SPEED-PLAN", "MakePlan's hash-set id dedup keeps the first listing and the old slot order: 1, 50, 500, 2000, mixed") {
	for (const int32_t n: {1, 50, 500, 2000}) {
		for (const bool mixed: {false, true}) {
			for (const Num kind: {static_cast<Num>(0), static_cast<Num>(1)}) PlanCase(testCase, n, mixed, kind);
		}
	}
}

KT1_CASE("FRM-SPEED-PLAN-SAME-ID", "MakePlan: one id listed 1,000 times is one slot, first listing wins") {
	std::vector<Member> v;
	for (int32_t i = 0; i < 1000; ++i) v.push_back(Unit(7, i == 0 ? Role::Front : Role::Artillery, i == 0 ? 3 : 4, static_cast<Num>(i), 0));
	Plan p;
	MakePlan(v, PlanOrder{0, 0, 0, 1, 0, 8}, Sf1(), Sf1Width, p);
	KT1_CHECK_EQ(p.slots.size(), static_cast<size_t>(1));
	Plan one;
	MakePlan(std::vector<Member>{v[0]}, PlanOrder{0, 0, 0, 1, 0, 8}, Sf1(), Sf1Width, one);
	KT1_CHECK_MSG(SamePlan(p, one), "the first listing must be the one planned");
}

// kt1findplace: a whole order's places, one after the other, plain and fast side by side. The ground is a made-up map of squares: a valley
// with walls, so that many units find no place at all
KT1_CASE("FRM-SPEED-FIND-PLACE", "kt1findplace gives every unit of an order the place of the plain search, or none where it has none") {
	const auto stands = [](uint32_t type, int32_t x, int32_t z) {
		const uint32_t h = static_cast<uint32_t>(x / 5) * 73u + static_cast<uint32_t>(z / 7) * 151u;
		return z > 60 && z < 100 + static_cast<int32_t>(type) && h % 5u != 0;
	};
	for (const float turn: {0.0f, 0.37f, 1.1f}) {
		for (const Num step: {2.0f, 3.5f}) {
			Lcg rng(static_cast<uint32_t>(turn * 100.0f) + static_cast<uint32_t>(step * 10.0f));
			AssignedGrid plain(MU * 4), fast(MU * 4);
			StandMemory ground;
			int32_t none = 0, moved = 0, wrong = 0;
			for (int32_t i = 0; i < 1200; ++i) {
				const Num across = static_cast<Num>(i % 40 - 20) * step * MU, behind = static_cast<Num>(i / 40) * step * MU;
				const Num reqX = 800.0f + across * std::cos(turn) - behind * std::sin(turn);
				const Num reqZ = 700.0f + across * std::sin(turn) + behind * std::cos(turn);
				const Num size = static_cast<Num>(1 + rng.Below(5));
				const uint32_t type = static_cast<uint32_t>(rng.Below(3));
				const auto look = [&](Num x, Num z) { return x >= 0 && z >= 0 && stands(type, static_cast<int32_t>(x / MU), static_cast<int32_t>(z / MU)); };
				const auto kept = [&](Num x, Num z) {
					return x >= 0 && z >= 0 && ground.Stands(type, static_cast<int32_t>(x / MU), static_cast<int32_t>(z / MU), [&] { return look(x, z); });
				};
				Num px = 0, pz = 0, fx = 0, fz = 0;
				const bool p = TakeSlot(reqX, reqZ, size, MU, look, plain, px, pz);
				const bool f = TakeSlot(reqX, reqZ, size, MU, kept, fast, fx, fz, true);
				if (p != f || px != fx || pz != fz) ++wrong;
				if (!p) ++none;
				else if (px != reqX || pz != reqZ) ++moved;
			}
			KT1_CHECK_EQ(wrong, 0);
			KT1_CHECK(none > 50 && moved > 50 && ground.Pages() > 1);
		}
	}
}

KT1_CASE("FRM-SPEED-SPIRAL-TAKEN", "SpiralTaken is IsFree for every spot of the spiral, also with odd sizes and places") {
	Lcg rng(4242u);
	const Num inf = std::numeric_limits<Num>::infinity();
	for (const int32_t n: {0, 1, 30, 900}) {
		AssignedGrid grid(MU * 4);
		for (int32_t i = 0; i < n; ++i)
			grid.Add({static_cast<Num>(rng.Below(1600)) * 0.73f - 500.0f, static_cast<Num>(rng.Below(1600)) * 0.73f - 500.0f, static_cast<Num>(rng.Below(12)) * 0.5f, rng.Below(6) == 0});
		if (n == 30) grid.Add({inf, 0, 3, false});
		int32_t wrong = 0;
		for (int32_t q = 0; q < 6; ++q) {
			const Num x = static_cast<Num>(rng.Below(900)) * 0.61f - 200.0f, z = static_cast<Num>(rng.Below(900)) * 0.61f - 200.0f, size = static_cast<Num>(rng.Below(6));
			const bool fly = q == 5;
			SpiralRows rows;
			KT1_CHECK(grid.SpiralTaken(x, z, size, MU, fly, rows));
			for (int32_t dx = -SPIRAL_RINGS; dx <= SPIRAL_RINGS; ++dx) for (int32_t dz = -SPIRAL_RINGS; dz <= SPIRAL_RINGS; ++dz) {
				const bool taken = ((rows[dx + SPIRAL_RINGS] >> (dz + SPIRAL_RINGS)) & 1u) != 0;
				if (taken == grid.IsFree(x + static_cast<Num>(dx) * MU, z + static_cast<Num>(dz) * MU, size, MU, fly)) ++wrong;
			}
		}
		KT1_CHECK_EQ(wrong, 0);
		SpiralRows rows;
		KT1_CHECK(!grid.SpiralTaken(inf, 0, 2, MU, false, rows));
	}
}
