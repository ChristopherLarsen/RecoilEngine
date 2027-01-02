/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Placement core, engine-free: the rules of place_rules.lua, with the expected values of game-build
// tools/test/cases/bld_placement.lua (same ids where the case is the same). Units, sites and ids are the tests' own.

#include "Game/KT1/Core/Placement/PlacementRules.h"
#include "Game/KT1/Core/Placement/TerrainHeights.h"
#include "Game/KT1/Core/Placement/PlacementSite.h"
#include "Game/KT1/Core/Placement/PlacementKinds.h"
#include "Game/KT1/Test/KT1Test.h"
#include "Game/KT1/Rules/Common/DepositRows.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <map>
#include <string>
#include <vector>

namespace {

using namespace KT1::Core::Placement;

KT1_CASE("TERRAIN-HEIGHT-UPDATE", "05-007/013: single height vertices invalidate adjacent cells at both map edges") {
	int lo = 4, hi = 4;
	KT1_CHECK(HeightUpdateRange(lo, hi, 8) && lo == 3 && hi == 5);
	lo = hi = 0;
	KT1_CHECK(HeightUpdateRange(lo, hi, 8) && lo == 0 && hi == 1);
	lo = hi = 8;
	KT1_CHECK(HeightUpdateRange(lo, hi, 8) && lo == 7 && hi == 8);
	lo = 1; hi = 6;
	KT1_CHECK(HeightUpdateRange(lo, hi, 8) && lo == 1 && hi == 6);
	lo = hi = 9;
	KT1_CHECK(!HeightUpdateRange(lo, hi, 8));
}

KT1_CASE("TERRAIN-MIP-PARTIAL", "a change of some heights leaves the same mips as making the whole map anew (late save L21165)") {
	constexpr int N = 32, LEVELS = 4;
	using Mips = std::vector<std::vector<float>>;
	const auto make = [&testCase](Mips& m, int x0, int z0, int x1, int z1) {
		for (int i = 0; i + 1 < LEVELS; ++i) {
			const int w = N >> i;
			ForMipPairs(x0, z0, x1, z1, i, [&](int x, int z) {
				KT1_CHECK(x + 1 < w && z + 1 < w);
				m[i + 1][x / 2 + z / 2 * w / 2] = (m[i][x + z * w] + m[i][x + 1 + z * w] + m[i][x + (z + 1) * w] + m[i][x + 1 + (z + 1) * w]) * 0.25f;
			});
		}
	};
	const auto flat = [] {
		Mips m;
		for (int i = 0; i < LEVELS; ++i) m.emplace_back((N >> i) * (N >> i), 0.0f);
		return m;
	};
	for (int lo = 0; lo < N; ++lo) {
		for (int hi = lo; hi < N; ++hi) {
			Mips part = flat(), whole;
			for (int z = lo; z <= hi; ++z)
				for (int x = lo; x <= hi; ++x) part[0][x + z * N] = static_cast<float>(1 + x + z);
			whole = part;
			make(part, lo, lo, hi, hi);
			make(whole, 0, 0, N - 1, N - 1);
			KT1_CHECK(part == whole);
		}
	}
}

KT1_CASE("PLC-DS46-SKIRT-LEVELS-UNDEFORMABLE", "DS-000046: a skirt levels on a non-deformable map; the stock terraform job does not") {
	KT1_CHECK(SiteLevels(true, true, true));
	KT1_CHECK(SiteLevels(true, true, false));
	KT1_CHECK(!SiteLevels(true, false, true));
	KT1_CHECK(SiteLevels(true, false, false));
	KT1_CHECK(!SiteLevels(false, true, false));
	KT1_CHECK(!SiteLevels(false, false, false));
}

KT1_CASE("TERRAIN-SKIRT", "05-030: use rotated placement bounds, with a tilted surface or a horizontal corner mean") {
	const auto f = Foundation::Skirt(24, 24, 16, 32, true, 8, 6, 6);
	KT1_CHECK(f.x0 == 1 && f.x1 == 5 && f.z0 == 2 && f.z1 == 4);
	const auto cut = Foundation::Skirt(4, 44, 16, 16, false, 8, 6, 6);
	KT1_CHECK(cut.x0 == 0 && cut.x1 == 2 && cut.z0 == 4 && cut.z1 == 6);
	float h[7][7] = {};
	h[2][1] = 2; h[2][5] = 6; h[4][1] = 10; h[4][5] = 22;
	const auto read = [&](int x, int z) { return h[z][x]; };
	const auto write = [&](int x, int z, float value) { h[z][x] = value; };
	KT1_CHECK(f.Level(false, read, write));
	KT1_CHECK(h[2][3] == 4 && h[3][3] == 10 && h[4][3] == 16 && h[3][4] == 12);
	KT1_CHECK(!f.Level(false, read, write));
	KT1_CHECK(f.Level(true, read, write));
	KT1_CHECK(h[2][1] == 10 && h[4][5] == 10 && h[3][4] == 10 && h[3][0] == 0 && h[1][3] == 0);
	KT1_CHECK(!f.Level(true, read, write));
}

// PARITY: lua.nx2 lua/sim/units/StructureUnit.lua 350 to 364: floor of the skirt's low edge, ceil of its high edge; the four
// corners there are read and every point between them, the lines included, is written (lua/sim/TerrainUtils.lua 55 to 66)
KT1_CASE("TERRAIN-SKIRT-HALF", "a skirt that ends on half squares levels out to the square lines outside it, and no further") {
	const auto f = Foundation::Skirt(28, 28, 16, 16, false, 8, 6, 6);   // a radar on the centre of square 3: its skirt is [2.5, 4.5]
	KT1_CHECK(f.x0 == 2 && f.x1 == 5 && f.z0 == 2 && f.z1 == 5);
	float h[7][7];
	for (auto& row : h) for (float& v : row) v = 9.0f;
	h[2][2] = 0; h[2][5] = 3; h[5][2] = 6; h[5][5] = 9;
	KT1_CHECK(f.Level(false, [&](int x, int z) { return h[z][x]; }, [&](int x, int z, float v) { h[z][x] = v; }));
	for (int z = 0; z < 7; ++z) for (int x = 0; x < 7; ++x)
		KT1_CHECK(std::fabs(h[z][x] - ((x >= 2 && x <= 5 && z >= 2 && z <= 5) ? float(x - 2 + 2 * (z - 2)) : 9.0f)) < 1e-4f);
	const auto factory = Foundation::Skirt(204, 204, 64, 64, false, 8, 64, 64);   // UEB0101: footprint 5, skirt 8: [21.5, 29.5]
	KT1_CHECK(factory.x0 == 21 && factory.x1 == 30 && factory.z0 == 21 && factory.z1 == 30);
}

KT1_CASE("TERRAIN-TER010-C", "TER-010 v2 C: a level-marked site with corners 2, 4, 6 and 8 becomes level at 5, and nothing outside it moves") {
	const auto f = Foundation::Skirt(24, 24, 32, 32, false, 8, 6, 6);
	KT1_CHECK(f.x0 == 1 && f.x1 == 5 && f.z0 == 1 && f.z1 == 5);
	float h[7][7];
	for (auto& row : h) for (float& v : row) v = 9.0f;
	h[1][1] = 2; h[1][5] = 4; h[5][1] = 6; h[5][5] = 8;
	KT1_CHECK(f.Level(true, [&](int x, int z) { return h[z][x]; }, [&](int x, int z, float v) { h[z][x] = v; }));
	for (int z = 0; z < 7; ++z) for (int x = 0; x < 7; ++x)
		KT1_CHECK_EQ(h[z][x], (x >= 1 && x <= 5 && z >= 1 && z <= 5) ? 5.0f : 9.0f);
}

KT1_CASE("PLACEMENT-DEPOSIT-ROWS", "02-064/066: preserve deposit dimensions without creating malformed sites") {
	KT1::Data::Node root;
	std::string error;
	KT1_CHECK(KT1::Data::ReadObject(R"({"points":[[32,48],[null,12],[64,96,4,2],[0,2,-1,1]],"hydrocarbon":[[128,192,2,2]]})", root, error));
	std::vector<Deposit> mass, hydro;
	KT1::MatchFacts::AppendDeposits(mass, root.Find("points"));
	KT1::MatchFacts::AppendDeposits(hydro, root.Find("hydrocarbon"));
	KT1_CHECK(mass.size() == 2 && mass[0].nx == 0 && mass[0].x == 32 && mass[1].nx == 4 && mass[1].nz == 2);
	KT1_CHECK(hydro.size() == 1 && hydro[0].x == 128 && hydro[0].nz == 2);
	if (mass.size() == 2) {
		const auto rect = DepositRect(mass[1], 16);
		KT1_CHECK(rect.x1 == 32 && rect.x2 == 96 && rect.z1 == 80 && rect.z2 == 112);
	}
}

constexpr float SITE_HALF = 16;          // a k22 site: 2 by 2 cells of 16 elmos

Rect Site(float x, float z, float half = SITE_HALF) { return Around(x, z, Half{half, half}); }

struct UOpt {
	bool idle = true, moving = false, airborne = false, carried = false, building = false, attacking = false, builder = false;
};
SiteUnit U(int id, int team, float x, float z, UOpt o = {}) {
	SiteUnit u;
	u.id = id;
	u.team = team;
	u.x = x;
	u.z = z;
	u.half = Half{8, 8};
	u.idle = o.idle;
	u.moving = o.moving;
	u.airborne = o.airborne;
	u.carried = o.carried;
	u.building = o.building;
	u.attacking = o.attacking;
	u.builder = o.builder;
	return u;
}

const PlanOptions OPTS{16, 4, 8, 48};    // place_values: cell, rings, gap, max tests

struct Result {
	Blockers b;
	std::vector<Planned> plan;
	std::vector<int> none;
	bool waits = false;
};

template<class F> Result Run(const Rect& site, const std::vector<SiteUnit>& units, F&& isFree) {
	Result r;
	SortBlockers(site, 0, units, r.b);
	Plan(site, units, r.b.move, OPTS, isFree, r.plan, r.none);
	r.waits = r.b.ground > 0;
	return r;
}
Result Run(const Rect& site, const std::vector<SiteUnit>& units) {
	return Run(site, units, [](float, float, const SiteUnit&) { return true; });
}

std::string Fmt(const std::vector<Planned>& plan) {
	std::string s;
	for (const Planned& p: plan) s += std::to_string(p.id) + "->(" + std::to_string(static_cast<int>(p.x)) + "," + std::to_string(static_cast<int>(p.z)) + ") ";
	return s;
}

KT1_CASE("PLACE-AUDIT-DEPTH", "audit-placement-rules: no global minimum water depth; water and sub use the kind's own MinWaterDepth") {
	PlacementConfig c;
	c.min_surface_depth = 2;                // ignored now
	c.min_sub_depth = 6;
	DefFacts d;
	d.buildOn = "water surface,sub";
	d.floatOnWater = true;
	Kind k = MakeKind(d, c);
	KT1_CHECK_EQ(k.surfaceDepth, 0.0f);
	SiteValues v = MakeSiteValues(c, 1024, 1024);
	auto shallow = [](float, float) { return -1.0f; };
	auto dry = [](float, float) { return 1.0f; };
	auto none = [](float, float) { return false; };
	auto no = [](DepositKind, float, float, float, float, bool) { return false; };
	float bx = 0, bz = 0;
	KT1_CHECK(CheckSite(k, 200, 200, 0, true, v, shallow, none, no, bx, bz) == Reason::NONE);   // was refused under 16 elmos
	KT1_CHECK(CheckSite(k, 200, 200, 0, true, v, dry, none, no, bx, bz) == Reason::WRONG_TERRAIN);
	DefFacts sub;
	sub.buildOn = "sub";
	sub.waterDepth = "3";                   // its own minimum, 24 elmos, for the sub layer too
	k = MakeKind(sub, c);
	KT1_CHECK(CheckSite(k, 200, 200, 0, true, v, [](float, float) { return -30.0f; }, none, no, bx, bz) == Reason::NONE);
	KT1_CHECK(CheckSite(k, 200, 200, 0, true, v, [](float, float) { return -20.0f; }, none, no, bx, bz) == Reason::WRONG_TERRAIN);
}

KT1_CASE("PLACE-AUDIT-SKIRT", "audit-placement-rules: the slope ring and the deposit refusal both cover the skirt, not just the footprint") {
	Kind k;
	k.structure = true;
	k.layers.land = true;
	k.variation = 8;
	k.skirtX = k.skirtZ = 64;               // a 2 by 2 footprint (16 elmos) in a 64-elmo skirt
	SiteValues v;
	v.mapX = v.mapZ = 1024;
	auto none = [](float, float) { return false; };
	auto no = [](DepositKind, float, float, float, float, bool) { return false; };
	float bx = 0, bz = 0;
	// a bump 24 elmos from the centre: outside the footprint, inside the skirt's ring
	auto lip = [](float x, float z) { return (std::fabs(x - 200) > 36 && std::fabs(x - 200) < 44 && std::fabs(z - 200) < 44) ? 30.0f : 10.0f; };
	KT1_CHECK(CheckSite(k, 200, 200, 0, true, v, lip, none, no, bx, bz) == Reason::TOO_STEEP);
	// a deposit 24 elmos off the centre: under the skirt only
	auto under = [](DepositKind, float x, float, float hx, float, bool) { return std::fabs(x + 24 - 200) <= hx; };
	KT1_CHECK(CheckSite(k, 200, 200, 0, true, v, [](float, float) { return 10.0f; }, none, under, bx, bz) == Reason::ON_DEPOSIT);
	Kind bare = k;
	bare.skirtX = bare.skirtZ = 0;           // no skirt: the footprint alone, 8 elmos half, misses it
	KT1_CHECK(CheckSite(bare, 200, 200, 0, true, v, [](float, float) { return 10.0f; }, none, under, bx, bz) == Reason::NONE);
}

KT1_CASE("PLACE-AUDIT-TREES", "audit-placement-rules: trees are not reclaimed before a build; they are destroyed at start with no yield") {
	KT1_CHECK(!ReclaimBeforeBuild(true));
	KT1_CHECK(ReclaimBeforeBuild(false));
}

KT1_CASE("BP1B-PROPS", "only marked props are reclaimed before a build, the nearest first; the rest go unpaid in a circle at the start") {
	using Params = std::map<std::string, std::string>;
	KT1_CHECK(ObstructsBuilding(Params{{"blocks_building", "1"}}));                          // a rock
	KT1_CHECK(ObstructsBuilding(Params{{"blocks_building", "1"}, {"is_tree", "1"}}));        // a tree group
	KT1_CHECK(!ObstructsBuilding(Params{{"blocks_building", "0"}, {"is_tree", "1"}}));       // a single tree
	KT1_CHECK(!ObstructsBuilding(Params{{"blocks_building", "0"}}));                         // a bush
	KT1_CHECK(ObstructsBuilding(Params{}) && !ObstructsBuilding(Params{{"is_tree", "1"}}));  // no mark: a wreck; an old tree def
	KT1_CHECK(GoesAtStart(false, false, 30, 0, 31) && !GoesAtStart(false, false, 31, 0, 31));   // under the radius, not at it
	KT1_CHECK(!GoesAtStart(false, false, 25, 25, 31));                                       // a circle, not a square
	KT1_CHECK(!GoesAtStart(true, false, 0, 0, 31) && !GoesAtStart(false, true, 0, 0, 31));
	std::vector<int> ids = {1, 2, 3, 4};
	NearestFirst(ids, {Prop{1, 100, 0}, Prop{2, 10, 0}, Prop{3, 50, 0}, Prop{4, 0, 10}}, 0, 0);
	KT1_CHECK(ids == std::vector<int>({2, 4, 3, 1}));
}

} // namespace

KT1_CASE("BLD-SHARED-CELLS", "BLD-005 B: a new order over an existing frame requires identical snapped cells") {
	constexpr int YARD = 1, LAB = 2;
	const Rect first = Around(1000, 1000, FootprintHalf(4, 2, 0));
	const Rect opposite = Around(1000, 1000, FootprintHalf(4, 2, 2));
	const Rect turned = Around(1000, 1000, FootprintHalf(4, 2, 1));
	const Rect offset = Around(1016, 1000, FootprintHalf(4, 2, 0));
	KT1_CHECK(SameBuildSite(YARD, first, YARD, opposite));
	KT1_CHECK(!SameBuildSite(YARD, first, LAB, first));
	KT1_CHECK(Overlap(first, turned) && !SameBuildSite(YARD, first, YARD, turned));
	KT1_CHECK(Overlap(first, offset) && !SameBuildSite(YARD, first, YARD, offset));
	KT1_CHECK(!SameBuildSite(YARD, first, YARD, Site(2000, 1000)));
}

KT1_CASE("BLD-QUEUED-ASSIST", "BLD-004 F/F2 and BLD-005 B2: queued overlapping sites share an unfinished own frame") {
	constexpr int YARD = 1, LAB = 2;
	const Rect first = Around(1168, 1296, FootprintHalf(4, 4, 0));
	const Rect shifted = Around(1184, 1312, FootprintHalf(4, 4, 0));
	const Rect touching = Around(first.x2 + (first.x2 - first.x1) / 2, 1296, FootprintHalf(4, 4, 0));
	KT1_CHECK(!SameBuildSite(YARD, first, YARD, shifted));
	KT1_CHECK(QueuedBuildAssist(0, YARD, first, first, 0, YARD, first, first, true));
	KT1_CHECK(PreferAssist(0, 9, 64, 1));
	KT1_CHECK(!PreferAssist(64, 1, 0, 9));
	KT1_CHECK(PreferAssist(64, 0, 64, 1));
	KT1_CHECK(!PreferAssist(64, 1, 64, 0));
	KT1_CHECK(QueuedBuildAssist(0, YARD, shifted, shifted, 0, YARD, first, first, true));
	KT1_CHECK(RedirectQueuedBuild(YARD, shifted, shifted, YARD, first, first, -1));
	KT1_CHECK(!RedirectQueuedBuild(YARD, shifted, shifted, YARD, first, first, 9523));   // already assisting
	KT1_CHECK(!RedirectQueuedBuild(YARD, first, first, YARD, first, first, -1));   // F2 uses the original order
	KT1_CHECK(!RedirectQueuedBuild(YARD, touching, touching, YARD, first, first, -1));
	KT1_CHECK(!RedirectQueuedBuild(LAB, shifted, shifted, YARD, first, first, -1));
	KT1_CHECK(!QueuedBuildAssist(0, YARD, shifted, shifted, 1, YARD, first, first, true));
	KT1_CHECK(!QueuedBuildAssist(0, YARD, shifted, shifted, 0, LAB, first, first, true));
	KT1_CHECK(!QueuedBuildAssist(0, YARD, shifted, shifted, 0, YARD, first, first, false));
	KT1_CHECK(!QueuedBuildAssist(0, YARD, touching, touching, 0, YARD, first, first, true));
}

KT1_CASE("BLD-QUEUED-ASSIST-SKIRT", "BLD-005 B2 one cell over: a generator (footprint one cell, skirt two) is assisted; two cells over is a site of its own") {
	constexpr int GEN = 3;
	const auto block = [](float x) { return Around(x, 1000, Half{4, 4}); };
	const auto place = [](float x) { return Around(x, 1000, Half{8, 8}); };
	KT1_CHECK(!Overlap(block(1008), block(1000)));   // the footprints only touch
	KT1_CHECK(SiteClash(block(1008), place(1008), block(1000), place(1000)));
	KT1_CHECK(QueuedBuildAssist(0, GEN, block(1008), place(1008), 0, GEN, block(1000), place(1000), true));
	KT1_CHECK(RedirectQueuedBuild(GEN, block(1008), place(1008), GEN, block(1000), place(1000), -1));
	KT1_CHECK(!RedirectQueuedBuild(GEN, block(1000), place(1000), GEN, block(1000), place(1000), -1));
	KT1_CHECK(!SiteClash(block(1016), place(1016), block(1000), place(1000)));
	KT1_CHECK(!QueuedBuildAssist(0, GEN, block(1016), place(1016), 0, GEN, block(1000), place(1000), true));
}

KT1_CASE("BLD-P1-A", "the idle own unit goes to the nearest free spot, (1032, 1000), outside the site") {
	const Rect site = Site(1000, 1000);
	const Result r = Run(site, {U(1, 0, 1010, 1000)});
	KT1_CHECK_EQ(r.plan.size(), size_t(1));
	KT1_CHECK_EQ(r.plan[0].x, 1032.0f);
	KT1_CHECK_EQ(r.plan[0].z, 1000.0f);
	KT1_CHECK(!Overlap(site, Around(r.plan[0].x, r.plan[0].z, Half{8, 8})));
	KT1_CHECK(r.waits);
}

KT1_CASE("BLD-P1-B", "two idle own units on one spot get two different spots, clear of the site and of each other") {
	const Rect site = Site(1000, 1000);
	const Result r = Run(site, {U(1, 0, 1010, 1000), U(2, 0, 1010, 1000)});
	KT1_CHECK_EQ(r.plan.size(), size_t(2));
	KT1_CHECK(!Overlap(Around(r.plan[0].x, r.plan[0].z, Half{8, 8}), Around(r.plan[1].x, r.plan[1].z, Half{8, 8})));
}

KT1_CASE("BLD-001-M", "an enemy unit idle in the footprint: not moved; the start waits") {
	const Result r = Run(Site(1000, 1000), {U(1, 1, 1000, 1000)});
	KT1_CHECK(r.b.move.empty());
	KT1_CHECK_EQ(r.b.others.size(), size_t(1));
	KT1_CHECK(r.plan.empty());
	KT1_CHECK(r.waits);
}

// PARITY:faf-re sim/Sim.cpp:27102 (who is asked), 26893-26925 (who holds the site)
KT1_CASE("BLD-001-N", "an own unit moving through, with orders or without: not asked; the start waits until it is off the site") {
	const Rect site = Site(1000, 1000);
	for (const bool idle : {false, true}) {
		const Result r = Run(site, {U(1, 0, 1000, 1000, {idle, true})});
		KT1_CHECK(r.b.move.empty() && r.b.busy.empty() && r.plan.empty());
		KT1_CHECK_EQ(r.b.own, 1);
		KT1_CHECK(r.waits);
		KT1_CHECK(!Run(site, {U(1, 0, 1100, 1000, {idle, true})}).waits);
	}
}

// PARITY:faf-re CUnitMobileBuildTask.cpp:627 (requireIdle 0), CUnitAttackTargetTask.cpp:688, 1331-1334
KT1_CASE("BLD-001-BUSY", "an own unit at rest with orders is asked as well, not one whose attack holds it, nor another army's; all of them hold the start") {
	const Result r = Run(Site(1000, 1000), {U(1, 0, 1000, 1000, {false}), U(2, 0, 990, 1000, {false, false, false, false, false, true}),
		U(3, 1, 1010, 1000, {false}), U(4, 0, 1000, 990)});
	KT1_CHECK((r.b.busy == std::vector<int>{0}));
	KT1_CHECK((r.b.move == std::vector<int>{3}));
	KT1_CHECK((r.b.others == std::vector<int>{2}));
	KT1_CHECK_EQ(r.b.ground, 4);
	KT1_CHECK(r.waits);
}

// PARITY:faf-re CUnitAttackTargetTask.cpp:1331-1334, 1372-1390; the original's run 20261223-182556
KT1_CASE("BLD-001-ATTACK", "a unit in an attack steps off ahead of its order when asked within a second of its shot, else its attack holds it") {
	constexpr int REST = 30;
	for (const auto& [since, asked] : {std::pair{0, true}, {30, true}, {31, false}, {149, false}}) {
		UOpt attack{false};
		attack.attacking = AttackHolds(since, REST);
		const Result r = Run(Site(1000, 1000), {U(1, 0, 1000, 1000, attack)});
		KT1_CHECK_EQ(r.b.busy.size(), size_t(asked ? 1 : 0));
		KT1_CHECK(r.b.move.empty() && r.waits);
	}
}

// PARITY:faf-re CUnitMobileBuildTask.cpp:627, sim/Sim.cpp:27072: no exception for a unit that guards the builder or builds the same site
KT1_CASE("BLD-001-HELPER", "a guard or co-builder at rest steps off ahead of its order, a moving one is not asked; the builder gets a bare goal") {
	UOpt guard{false}, walks{false, true}, builder{false};
	builder.builder = true;
	UOpt turns = builder;
	turns.moving = true;
	const std::vector<SiteUnit> units{U(1, 0, 1000, 1000, builder), U(2, 0, 990, 1000, guard), U(3, 0, 1010, 1000, walks), U(4, 0, 1000, 990)};
	const Result r = Run(Site(1000, 1000), units);
	KT1_CHECK((r.b.move == std::vector<int>{0, 3}));
	KT1_CHECK((r.b.busy == std::vector<int>{1}));
	KT1_CHECK(KeepsOrders(units[1]));
	KT1_CHECK(!KeepsOrders(units[0]) && !KeepsOrders(units[3]));
	KT1_CHECK((Run(Site(1000, 1000), {U(1, 0, 1000, 1000, turns)}).b.move == std::vector<int>{0}));
}

// Playtest 12-31, bug 3: three engineers at a generator, Shift and a site under their feet: they left the generator half built
KT1_CASE("BLD-005-QUEUED", "a builder at other work stays there while the site it stands on waits in its queue, and steps off when its turn comes") {
	std::vector<SiteUnit> units{U(1, 0, 1000, 1000, {false}), U(2, 0, 990, 1000, {false}), U(3, 0, 1000, 990)};
	MarkBuilder(units, 1, false);
	const Result queued = Run(Site(1000, 1000), units);
	KT1_CHECK((queued.b.move == std::vector<int>{2}));   // the idle one alone
	KT1_CHECK((queued.b.busy == std::vector<int>{0, 1}));
	MarkBuilder(units, 1, true);
	const Result begun = Run(Site(1000, 1000), units);
	KT1_CHECK((begun.b.move == std::vector<int>{0, 2}));
	KT1_CHECK((begun.b.busy == std::vector<int>{1}));
}

KT1_CASE("BLD-P1-E", "bounded: with no free ground, no spot and at most clear_max_tests tests") {
	int tests = 0;
	const Result r = Run(Site(1000, 1000, 48), {U(1, 0, 1000, 1000)}, [&](float, float, const SiteUnit&) { ++tests; return false; });
	KT1_CHECK(r.plan.empty());
	KT1_CHECK_EQ(r.none.size(), size_t(1));
	KT1_CHECK(tests > 0 && tests <= OPTS.maxTests);
	KT1_CHECK(r.waits);   // PARITY:faf-re sim/Sim.cpp:26893-26925: it holds the site all the same
}

// RR-13. PARITY: faf-re CFactoryBuildTask.cpp:402, sim/Sim.cpp:27072 (read by Windows)
KT1_CASE("BLD-PAD-ASIDE", "a taken pad: only the army's own idle units at rest go, to the nearest free spot outside the factory") {
	const Rect pad = Around(1000, 1000, Half{8, 8}), factory = Around(1000, 1000, Half{40, 40});
	const std::vector<SiteUnit> units{U(9, 0, 1006, 1000), U(2, 1, 1000, 1000), U(3, 0, 1000, 1000, {false, false}),
		U(4, 0, 1000, 1000, {true, true}), U(5, 0, 1000, 1000, {true, false, true}), U(6, 0, 1030, 1000), U(1, 0, 996, 1000)};
	std::vector<int> move, none;
	StepAsideUnits(pad, 0, units, move);
	KT1_CHECK((move == std::vector<int>{6, 0}));      // units 1 and 9: not another army's, a busy, a moving, a flying one, nor one beside the pad
	std::vector<Planned> plan;
	const auto free = [&](float x, float z, const SiteUnit& u) { return !Overlap(Around(x, z, u.half), factory); };
	Plan(Union(pad, factory), units, move, OPTS, free, plan, none);
	KT1_CHECK(none.empty() && plan.size() == 2);
	for (const Planned& p : plan) KT1_CHECK(!Overlap(Around(p.x, p.z, Half{8, 8}), factory));
	KT1_CHECK(plan[0].x < 1000 && plan[1].x > 1000);   // each on its own side
	KT1_CHECK(!Overlap(Around(plan[0].x, plan[0].z, Half{8, 8}), Around(plan[1].x, plan[1].z, Half{8, 8})));
}

KT1_CASE("BLD-PAD-SQUARES", "a unit holds the site by the map squares it blocks: one whose box ends short of it is asked too") {
	const Rect pad = Around(1000, 1000, Half{8, 8});
	SiteUnit u = U(1, 0, 1017, 1000);
	std::vector<int> move;
	StepAsideUnits(pad, 0, {u}, move);
	KT1_CHECK(move.empty());
	u.offX = -3;                                       // its squares: 1006 to 1022
	StepAsideUnits(pad, 0, {u}, move);
	KT1_CHECK((move == std::vector<int>{0}));
	KT1_CHECK(Run(pad, {u}).waits);     // a builder's site waits for it as well
}

KT1_CASE("BLD-PAD-LEAVING", "a unit on its way off the pad stops holding it at the clear distance; an idle one holds it anywhere on it") {
	KT1_CHECK(HoldsPad(true, 1.4f * 1.4f, 1.5f));
	KT1_CHECK(!HoldsPad(true, 1.6f * 1.6f, 1.5f));
	KT1_CHECK(HoldsPad(false, 0, 1.5f) && HoldsPad(false, 7.0f * 7.0f, 1.5f));
}

KT1_CASE("BLD-PAD-STANDS-IN", "a unit on a factory's pad stands in it, one pressed against its wall does not (RR13-OWN, L24249)") {
	KT1_CHECK(StandsIn(0, 0, 20, 20, 8) && StandsIn(-11.5f, 11.5f, 20, 20, 8));
	KT1_CHECK(!StandsIn(12, 0, 20, 20, 8) && !StandsIn(0, -12, 20, 20, 8));
	KT1_CHECK(!StandsIn(19, 0, 20, 20, 8) && !StandsIn(24, 0, 20, 20, 8));
	KT1_CHECK(StandsIn(0, 20, 20, 32, 8) && !StandsIn(20, 0, 20, 32, 8));
}

KT1_CASE("BLD-PAD-HELD", "an idle unit holds the pad until its box is off the footprint of the unit to come; a leaving one does not") {
	const Rect pad = Around(1200, 1600, Half{8, 8});
	// the scout of probe 1235: 0.8 elmos off the pad's middle it had left the middle's map square
	KT1_CHECK(IdleHolds(pad, U(1, 0, 1199.2f, 1600), 4, false));
	KT1_CHECK(IdleHolds(pad, U(1, 1, 1189, 1600), 4, false));          // anyone's, 11 off: the boxes still meet at 12
	KT1_CHECK(!IdleHolds(pad, U(1, 0, 1187, 1600), 4, false));         // off it
	KT1_CHECK(!IdleHolds(pad, U(1, 0, 1224, 1612), 4, false));         // beside the pad
	KT1_CHECK(!IdleHolds(pad, U(1, 0, 1200, 1600), 4, true));          // on its way out: HoldsPad's distance counts
	KT1_CHECK(!IdleHolds(pad, U(1, 0, 1200, 1600, {true, false, true}), 4, false));   // flying over
}

KT1_CASE("BLD-PAD-RETRY", "a taken pad is asked at once, then every 5 s; a new order asks at once") {
	int next = 0, asks = 0;
	const int every = static_cast<int>(STEP_ASIDE_S * 30);
	for (int f = 1000; f < 1000 + 4 * every; ++f) asks += AskNow(f, every, next) ? 1 : 0;
	KT1_CHECK_EQ(asks, 4);
	next = 0;
	KT1_CHECK(AskNow(1000 + 4 * every - 1, every, next));
}

// PARITY: faf-re CUnitMobileBuildTask.cpp:593, 611-629
KT1_CASE("BLD-001-AGAIN", "an own unit with orders that finds no free spot stays: asked at once and every 5 s, 11 times; the build order goes after 54 s") {
	const int every = static_cast<int>(STEP_ASIDE_S * 30), giveUp = static_cast<int>(GIVEUP_S * 30);
	const auto noSpot = [](float, float, const SiteUnit&) { return false; };
	for (const int first : {0, 1000}) {                // a new site starts the count again
		int next = 0, frame = first;
		std::vector<int> asks;
		for (; !GivesUp(frame, first, giveUp) && frame < first + 10 * giveUp; ++frame) {
			const Result r = Run(Site(1000, 1000), {U(1, 0, 1000, 1000, {false})}, noSpot);
			KT1_CHECK(r.waits && r.b.busy == std::vector<int>{0});
			if (AskNow(frame, every, next)) asks.push_back(frame - first);
		}
		KT1_CHECK_EQ(frame - first, 54 * 30);
		KT1_CHECK_EQ(asks.size(), size_t(11));
		KT1_CHECK(asks.front() == 0 && asks.back() == 50 * 30);
	}
}

KT1_CASE("BLD-P1-F", "the nearest spot is taken (east): the next nearest, (1016, 968), north before the equal south one") {
	const Result r = Run(Site(1000, 1000), {U(1, 0, 1010, 1000)}, [](float x, float, const SiteUnit&) { return x <= 1020; });
	KT1_CHECK_EQ(r.plan.size(), size_t(1));
	KT1_CHECK_EQ(r.plan[0].x, 1016.0f);
	KT1_CHECK_EQ(r.plan[0].z, 968.0f);
}

KT1_CASE("BLD-P1-G", "deterministic: the same plan whatever order the units come in") {
	const Rect site = Site(1000, 1000, 32);
	const SiteUnit a = U(3, 0, 990, 1010), b = U(1, 0, 1000, 1000), c = U(2, 0, 1020, 985);
	const std::string p1 = Fmt(Run(site, {a, b, c}).plan), p2 = Fmt(Run(site, {b, c, a}).plan);
	KT1_CHECK_EQ(p1, p2);
	KT1_CHECK(!p1.empty());
}

KT1_CASE("BLD-P3-A", "a carried unit, a unit being built and an aircraft over the site never block the start") {
	UOpt carried, built, air;
	carried.carried = true;
	built.building = true;
	air.idle = false;
	air.airborne = true;
	const Result r = Run(Site(1000, 1000), {U(1, 0, 1000, 1000, carried), U(2, 1, 1000, 1000, built), U(3, 1, 1000, 1000, air)});
	KT1_CHECK_EQ(r.b.ground, 0);
	KT1_CHECK(!r.waits);
}

KT1_CASE("BLD-001-D", "props under the site go in id order: one with no footprint by its position, a blocking one by overlap") {
	const Rect site = Site(200, 200);
	std::vector<int> ids;
	PropsToClear(site, {Prop{13, 216, 216}, Prop{12, 200, 200}, Prop{14, 300, 300}, Prop{11, 223, 200, 8, 8}, Prop{15, 224.5f, 200, 8, 8}}, ids);
	KT1_CHECK_EQ(ids.size(), size_t(3));
	KT1_CHECK_EQ(ids[0], 11);
	KT1_CHECK_EQ(ids[1], 12);
	KT1_CHECK_EQ(ids[2], 13);
}

KT1_CASE("BLD-P2-MIXED", "clearing an empty auto-reclaim target leaves the other props for the builder") {
	const Rect site = Site(200, 200);
	const std::vector<Prop> props{{7, 200, 200}, {0, 223, 200, 8, 8}, {12, 300, 300}};
	std::vector<int> ids;
	PropsToClear(site, props, ids, 0);
	KT1_CHECK_EQ(ids.size(), size_t(1));
	KT1_CHECK_EQ(ids[0], 0);
	PropsToClear(site, props, ids, 12);
	KT1_CHECK(ids.empty());
	PropsToClear(site, props, ids);
	KT1_CHECK_EQ(ids.size(), size_t(2));
	KT1_CHECK_EQ(ids[1], 7);
}

KT1_CASE("BLD-CLUSTER-END", "a site over the end tree of a wide cluster is over the cluster, which its builder reclaims first; one between or past the trees is not") {
	Prop cluster{21, 200, 200, 4, 4};                        // TEST-ONLY: 50 elmos wide, its middle one 8 x 8 square
	cluster.trees = {{200, 200}, {172, 200}, {222, 218}};
	std::vector<int> ids;
	PropsToClear(Site(228, 220, 8), {cluster}, ids);
	KT1_CHECK(ids == std::vector<int>({21}));
	const Prop middleOnly{21, 200, 200, 4, 4};
	KT1_CHECK(!Under(Site(228, 220, 8), middleOnly));        // as it was: the building stood in the trees
	KT1_CHECK(!Under(Site(186, 216, 8), cluster));
	KT1_CHECK(!Under(Site(240, 218, 8), cluster));
	QueueHead q;
	q.hasFront = q.hasNext = true;
	constexpr int MAX_UNITS = 32000, RECLAIM = 90;
	q.frontId = RECLAIM; q.frontParams = 1; q.frontParam0 = float(21 + MAX_UNITS); q.nextId = -7;
	const Rect site = Site(228, 220, 8);
	KT1_CHECK(SiteClearing(q, cluster, MAX_UNITS, false, RECLAIM, &site));
}

// The other half of Z, a wreck of the same kind on the exact spot, is WRECK-REBUILD and ECOB-REBUILD-HEALTH
KT1_CASE("BLD-001-Z-CLEARED", "BLD-001-Z, R4: a wreck on the site is reclaimed before the start; one whose centre is a cell past the edge is left") {
	const Rect site = Site(200, 200, 8);                     // a T1 generator's footprint, [192, 208]
	const Prop on{31, 200, 200}, past{32, 224, 200};
	std::vector<int> ids;
	PropsToClear(site, {past, on}, ids);
	KT1_CHECK(ids == std::vector<int>({31}));
	KT1_CHECK(ReclaimBeforeBuild(false));                    // a wreck is worked off by the builder; a tree goes at the start
	constexpr int MAX_UNITS = 32000, RECLAIM = 90;
	QueueHead q;
	q.hasFront = q.hasNext = true;
	q.frontId = RECLAIM; q.frontParams = 1; q.frontParam0 = float(31 + MAX_UNITS); q.nextId = -7;
	KT1_CHECK(SiteClearing(q, on, MAX_UNITS, false, RECLAIM, &site));      // that reclaim stands in front of the build order
	KT1_CHECK(!SiteClearing(q, past, MAX_UNITS, false, RECLAIM, &site));
}

KT1_CASE("BLD-P2-CLEAR", "a reclaim in front of a build order over its prop is the site's clearing; by hand, of another prop or alone it is not") {
	const Rect site = Site(200, 200);
	const Prop f{7, 205, 200};
	constexpr int MAX_UNITS = 32000, RECLAIM = 90;
	QueueHead q;
	q.hasFront = q.hasNext = true;
	q.frontId = RECLAIM; q.frontParams = 1; q.frontParam0 = float(7 + MAX_UNITS); q.nextId = -42;
	KT1_CHECK(SiteClearing(q, f, MAX_UNITS, false, RECLAIM, &site));
	KT1_CHECK(!SiteClearing(q, f, MAX_UNITS, true, RECLAIM, &site));        // given by hand
	KT1_CHECK(!SiteClearing(q, f, MAX_UNITS, false, RECLAIM, nullptr));     // the next order has no site
	const Rect far = Site(400, 400);
	KT1_CHECK(!SiteClearing(q, f, MAX_UNITS, false, RECLAIM, &far));        // the prop is not under it
	QueueHead other = q;
	other.frontParam0 = float(8 + MAX_UNITS);
	KT1_CHECK(!SiteClearing(other, f, MAX_UNITS, false, RECLAIM, &site));   // a reclaim of another prop
	QueueHead alone = q;
	alone.hasNext = false;
	KT1_CHECK(!SiteClearing(alone, f, MAX_UNITS, false, RECLAIM, &site));
	QueueHead move = q;
	move.nextId = 10;
	KT1_CHECK(!SiteClearing(move, f, MAX_UNITS, false, RECLAIM, &site));    // not a build order behind it
}

KT1_CASE("BLD-SKIRT-OCCUPANCY", "a clearance rectangle can miss the hull but overlap its foundation") {
	const Rect block = Site(100, 100, 16), skirt = Site(100, 100, 24);
	const Rect probe = Site(124, 100, 4);
	KT1_CHECK(!Overlap(probe, block));
	KT1_CHECK(Overlap(probe, skirt));
	KT1_CHECK(!Overlap(Site(128, 100, 4), skirt));
}

KT1_CASE("BLD-006-CLASH", "a site clashes when its blocking or its skirt overlaps the other's skirt; touching edges may") {
	const Rect block = Site(100, 100, 16), skirt = Site(100, 100, 24);
	KT1_CHECK(!SiteClash(Site(148, 100, 16), Site(148, 100, 24), block, skirt));      // PARITY: skirts flush, edges touch
	KT1_CHECK(SiteClash(Site(140, 100, 16), Site(140, 100, 24), block, skirt));       // blocking touches the skirts, but the skirts overlap by 8
	KT1_CHECK(SiteClash(Site(145, 100, 16), Site(145, 100, 24), block, skirt));       // PARITY: skirts overlap: a clash
	KT1_CHECK(SiteClash(Site(130, 100, 16), Site(130, 100, 24), block, skirt));
	KT1_CHECK_EQ(FreeWidth(block, Site(148, 100, 16), 0), 16.0f);
	KT1_CHECK(Passes(16, 16) && !Passes(0, 0) && !Passes(15, 16));
}

KT1_CASE("BLD-006-T4-SITES", "the T4 structures' sites: a skirt of 9, 8 or 10 squares round a footprint of 6, 5 or 7; neighbours stand skirt to skirt") {
	struct Site4 { int footprint, skirt; float at; };
	// PARITY: XEB2402_unit.bp 85/128, UEB2401_unit.bp 83/119, XAB2307_unit.bp 80/116 (Footprint.SizeX, Physics.SkirtSizeX).
	// at: where an order at 203 builds. PARITY: faf-re sim/STIMap.cpp 3209 to 3217, 3642 to 3652: the footprint snaps, so an odd one
	// is centred on a square and an even one on a line: 203 is 25.375 squares; the low edges 22.375, 22.875 and 21.875 round to
	// 22, 23 and 22, so the centres are 25, 25.5 and 25.5. The skirt plays no part (resource/blueprints/RUnitBlueprint.cpp 898 to 927)
	constexpr Site4 SITES[] = {{6, 9, 200}, {5, 8, 204}, {7, 10, 204}};
	constexpr float SQUARE = 8, CELL = 16;
	for (const Site4& s : SITES) {
		const float skirt = float(s.skirt) * SQUARE;
		float bx = 0, bz = 0;
		SnapKind(203, 203, s.footprint, s.footprint, 0, CELL, true, bx, bz);
		KT1_CHECK_EQ(bx, s.at);
		KT1_CHECK_EQ(bz, s.at);
		const float half = float(s.footprint) * SQUARE / 2;
		const Rect block = Site(bx, bz, half), place = Site(bx, bz, skirt / 2);
		KT1_CHECK(!SiteClash(Site(bx + skirt, bz, half), Site(bx + skirt, bz, skirt / 2), block, place));   // a second one, flush
		KT1_CHECK(SiteClash(Site(bx + skirt - SQUARE, bz, half), Site(bx + skirt - SQUARE, bz, skirt / 2), block, place));
		// a storage (UEB1105: footprint 1, skirt 2) flush against the skirt, then one square into it: still clear of the footprint
		const float flush = bx + skirt / 2 + SQUARE;
		KT1_CHECK(!SiteClash(Site(flush, bz, SQUARE / 2), Site(flush, bz, SQUARE), block, place));
		KT1_CHECK(SiteClash(Site(flush - SQUARE, bz, SQUARE / 2), Site(flush - SQUARE, bz, SQUARE), block, place));
		KT1_CHECK(!Overlap(Site(flush - SQUARE, bz, SQUARE / 2), block));
	}
}

KT1_CASE("BLD-006-PLACEHALF", "the placement half sizes come from place_x, place_z, turned with the facing; none: the footprint") {
	const Half f = PlaceHalf(4, 2, false, 0, 0, 1);
	KT1_CHECK_EQ(f.x, 8.0f);
	KT1_CHECK_EQ(f.z, 16.0f);
	const Half p = PlaceHalf(4, 2, true, 48, 32, 3);
	KT1_CHECK_EQ(p.x, 16.0f);
	KT1_CHECK_EQ(p.z, 24.0f);
}

KT1_CASE("BLD-002-TERRAIN", "wrong terrain before too steep; one-stride footprints count their edges for the slope") {
	Layers land;
	land.land = true;
	Layers sea;
	sea.water = true;
	const auto flat = [](float, float) { return 10.0f; };
	const auto ramp = [](float x, float) { return x / 4; };
	const auto wet = [](float x, float) { return x < 108 ? -10.0f : 50.0f; };
	KT1_CHECK(TestTerrain(land, flat, Site(100, 100), 8, 2, 32, false, 0) == Terrain::OK);
	KT1_CHECK(TestTerrain(land, ramp, Site(100, 100), 8, 2, 4, false, 0) == Terrain::TOO_STEEP);
	KT1_CHECK(TestTerrain(land, wet, Site(100, 100), 8, 2, 1000, false, 0) == Terrain::WRONG_TERRAIN);
	KT1_CHECK(TestTerrain(sea, [](float, float) { return -1.0f; }, Site(100, 100), 8, 2, 32, false, 0) == Terrain::WRONG_TERRAIN);
	KT1_CHECK(TestTerrain(sea, [](float, float) { return -3.0f; }, Site(100, 100), 8, 2, 32, false, 0) == Terrain::OK);
	// one square (8 elmos, one stride): the centre alone would be flat; the corners give 2 of slope
	KT1_CHECK(TestTerrain(land, ramp, Site(100, 100, 4), 8, 2, 1.5f, false, 0) == Terrain::TOO_STEEP);
	std::vector<Point> s;
	Samples(Around(100, 100, Half{12, 4}), 8, s);
	KT1_CHECK_EQ(s.size(), size_t(3));                 // x: 92, 100, 108 (the far edge); z: 100
	KT1_CHECK_EQ(s[2].x, 108.0f);

	// BLD-002-LOOSE: only the ring outside the skirt counts; highest minus lowest may be the variation and one map unit (8 elmos) more.
	// The variation is in elmos, as Kind::variation (1 map unit, the default: 8)
	const Rect ring{84, 84, 116, 116};
	KT1_CHECK(TestRing(flat, ring, 8, 8.0f, 8.0f));
	KT1_CHECK(TestRing([](float x, float) { return x < 100 ? 8.0f : 16.0f; }, ring, 8, 8.0f, 8.0f));
	KT1_CHECK(TestRing([](float x, float) { return x < 100 ? 8.0f : 24.0f; }, ring, 8, 8.0f, 8.0f));       // exactly the limit
	KT1_CHECK(!TestRing([](float x, float) { return x < 100 ? 8.0f : 24.5f; }, ring, 8, 8.0f, 8.0f));
	KT1_CHECK(TestRing(flat, ring, 8, 1.0f, 8.0f));
	KT1_CHECK(TestRing([](float x, float z) { return (x > 90 && x < 110 && z > 90 && z < 110) ? 99.0f : 8.0f; }, ring, 8, 8.0f, 8.0f)); // inside ignored
	KT1_CHECK(TestRing(ramp, ring, 8, std::numeric_limits<float>::infinity(), 8.0f));
}

KT1_CASE("WATER-1-G2-DEPTH", "a kind's own water depth (customParams.min_water_depth, map units) replaces min_surface_depth: 1.5 naval, 1 AA") {
	PlacementConfig c;
	DefFacts nav;
	nav.buildOn = "water surface";
	nav.floatOnWater = true;
	nav.minWaterDepth = 12;
	nav.waterDepth = "1.5";
	Kind k = MakeKind(nav, c);
	KT1_CHECK_EQ(k.surfaceDepth, 12.0f);
	KT1_CHECK(TestTerrain(k.layers, [](float, float) { return -13.0f; }, Site(100, 100), 8, k.surfaceDepth, k.variation, false, 0) == Terrain::OK);
	KT1_CHECK(TestTerrain(k.layers, [](float, float) { return -11.0f; }, Site(100, 100), 8, k.surfaceDepth, k.variation, false, 0) == Terrain::WRONG_TERRAIN);
	DefFacts aa;
	aa.buildOn = "land,water surface";
	aa.floatOnWater = true;
	aa.minWaterDepth = -10000000;           // the land-and-water engine value (eco_unitdef LAND_OK_MIN_DEPTH)
	aa.waterDepth = "1";
	k = MakeKind(aa, c);
	KT1_CHECK_EQ(k.surfaceDepth, 8.0f);
	KT1_CHECK(TestTerrain(k.layers, [](float, float) { return -9.0f; }, Site(100, 100), 8, k.surfaceDepth, k.variation, false, 0) == Terrain::OK);
	KT1_CHECK(TestTerrain(k.layers, [](float, float) { return -7.0f; }, Site(100, 100), 8, k.surfaceDepth, k.variation, false, 0) == Terrain::WRONG_TERRAIN);
}

KT1_CASE("WATER-1-G3-STRADDLE", "a kind with several layers needs one layer for the whole site: half beach, half sea is refused") {
	Layers aa;
	aa.land = true;
	aa.water = true;
	Layers mex;
	mex.land = true;
	mex.seaFloor = true;
	const auto shore = [](float x, float) { return x < 100 ? -20.0f : 1.0f; };   // west half deep water, east half dry
	KT1_CHECK(TestTerrain(aa, shore, Site(100, 100), 8, 8, 1000, false, 0) == Terrain::WRONG_TERRAIN);
	KT1_CHECK(TestTerrain(mex, shore, Site(100, 100), 8, 8, 1000, false, 0) == Terrain::WRONG_TERRAIN);
	KT1_CHECK(TestTerrain(aa, [](float, float) { return 1.0f; }, Site(100, 100), 8, 8, 1000, false, 0) == Terrain::OK);
	KT1_CHECK(TestTerrain(aa, [](float, float) { return -20.0f; }, Site(100, 100), 8, 8, 1000, false, 0) == Terrain::OK);
	KT1_CHECK(TestTerrain(mex, [](float, float) { return -20.0f; }, Site(100, 100), 8, 8, 1000, false, 0) == Terrain::OK);
}

KT1_CASE("WATER-1-G4-FLOAT-SLOPE", "a floating structure ignores the seabed's slope; land and sea-floor kinds keep the limit") {
	Layers sea;
	sea.water = true;
	Layers aa;
	aa.land = true;
	aa.water = true;
	Layers floor;
	floor.seaFloor = true;
	const auto deepRamp = [](float x, float) { return -200.0f + x / 2; };   // -154 to -146 over the site: 8 elmos of slope, all deep
	KT1_CHECK(TestTerrain(sea, deepRamp, Site(100, 100), 8, 12, 4, false, 0) == Terrain::OK);
	KT1_CHECK(TestTerrain(aa, deepRamp, Site(100, 100), 8, 8, 4, false, 0) == Terrain::OK);
	KT1_CHECK(TestTerrain(floor, deepRamp, Site(100, 100), 8, 0, 4, false, 0) == Terrain::TOO_STEEP);
	const auto ramp = [](float x, float) { return x / 2; };                 // dry: the land limit holds
	KT1_CHECK(TestTerrain(aa, ramp, Site(100, 100), 8, 8, 4, false, 0) == Terrain::TOO_STEEP);
}

KT1_CASE("PLACE-SKIRT-EDGE", "DS-000113: a site whose placement skirt leaves the map is refused, its footprint inside or not") {
	Kind k;                                                 // a T1 land factory: 5x5 squares, a 64-elmo skirt
	k.structure = k.fine = true;
	k.layers.land = true;
	k.variation = 16;
	k.xsize = k.zsize = 5;
	k.placeX = k.placeZ = 64;
	SiteValues v;
	v.mapX = v.mapZ = 2048;
	auto flat = [](float, float) { return 10.0f; };
	auto none = [](float, float) { return false; };
	auto no = [](DepositKind, float, float, float, float, bool) { return false; };
	float bx = 0, bz = 0;
	KT1_CHECK(CheckSite(k, 20, 1004, 0, true, v, flat, none, no, bx, bz) == Reason::OUTSIDE_MAP);     // the skirt reaches x = -12
	KT1_CHECK(CheckSite(k, 2028, 1004, 0, true, v, flat, none, no, bx, bz) == Reason::OUTSIDE_MAP);
	KT1_CHECK(CheckSite(k, 1004, 20, 0, true, v, flat, none, no, bx, bz) == Reason::OUTSIDE_MAP);
	KT1_CHECK(CheckSite(k, 44, 1004, 0, true, v, flat, none, no, bx, bz) == Reason::NONE);
	k.placeZ = 32;                                          // the skirt turns with the building
	KT1_CHECK(CheckSite(k, 20, 1004, 1, true, v, flat, none, no, bx, bz) == Reason::NONE);
	k.placeX = k.placeZ = 0;                                // no skirt: the footprint alone, as before
	KT1_CHECK(CheckSite(k, 20, 1004, 0, true, v, flat, none, no, bx, bz) == Reason::NONE);
}

// Issue 282: the rule gives an order again wherever the engine would build elsewhere, so its own centre must be the engine's.
// Else the order it gives is again "elsewhere": AllowCommand calls itself until "C stack overflow"
KT1_CASE("BLD-001-ENGINE-CENTRE", "issue 282: the placement rule and Pos2BuildPos build a kind at one centre, so no order is given again without end") {
	struct Case { int xsize, zsize; };
	// footprint squares: radar, extractor, storage or wall; land factory; naval factory; hydrocarbon plant; torpedo launcher;
	// uneven; T4-FAC-AIR-A; T4-MEGA-Y
	constexpr Case CASES[] = {{1, 1}, {5, 5}, {6, 8}, {3, 3}, {2, 2}, {1, 2}, {6, 6}, {7, 7}};
	constexpr float CELL = 16;
	for (const Case& c : CASES) {
		for (int facing = 0; facing < 4; ++facing) {
			const bool turned = (facing & 1) != 0;
			const int nx = turned ? c.zsize : c.xsize;
			const int nz = turned ? c.xsize : c.zsize;
			for (float at = 200; at < 232; at += 1) {
				const float x = at, z = 431 - at;
				float bx = 0, bz = 0, again = 0, againZ = 0;
				SnapKind(x, z, c.xsize, c.zsize, facing, CELL, true, bx, bz);
				KT1_CHECK(bx == SnapSquareLine(x, nx) && bz == SnapSquareLine(z, nz));     // no order is given again
				KT1_CHECK(bx == SnapSquareLine(bx, nx) && bz == SnapSquareLine(bz, nz));   // and one at the centre stays
				SnapKind(bx, bz, c.xsize, c.zsize, facing, CELL, true, again, againZ);
				KT1_CHECK(again == bx && againZ == bz);
			}
		}
	}
	float bx = 0, bz = 0;
	// PARITY: faf-re sim/STIMap.cpp 3642 to 3652: low edge 25.375 - 2.5 = 22.875, rounded to 23; centre 25.5 squares
	SnapKind(203, 203, 5, 5, 0, CELL, true, bx, bz);           // a land factory: its middle square; the 8-square skirt ends on half squares
	KT1_CHECK(bx == 204 && bz == 204);
	SnapKind(203, 203, 5, 5, 0, CELL, false, bx, bz);  // not a fine kind: the footprint on the build grid, as before
	float cx = 0, cz = 0;
	Snap(203, 203, FootprintHalf(5, 5, 0), CELL, false, cx, cz);
	KT1_CHECK(bx == cx && bz == cz);
	Kind k;                                                    // the check judges, and gives back, the same centre
	k.structure = k.fine = true;
	k.layers.land = true;
	k.variation = 16;
	k.xsize = k.zsize = 5;
	k.placeX = k.placeZ = 64;
	SiteValues v;
	v.mapX = v.mapZ = 2048;
	KT1_CHECK(CheckSite(k, 203, 203, 0, true, v, [](float, float) { return 10.0f; }, [](float, float) { return false; },
		[](DepositKind, float, float, float, float, bool) { return false; }, bx, bz) == Reason::NONE);
	KT1_CHECK(bx == 204 && bz == 204);
	// DS-000247: the hydrocarbon check nests the deposit with the footprint at the engine's own snap: a plant (3 squares) builds on
	// the centre of the deposit or not at all. PARITY: a size 3 deposit at 200 (25 squares) has its low edge at 23.5, a tie to 24, so its
	// centre is 25.5 squares, 204 (faf-re resource/CSimResources.cpp 18 to 30)
	const Deposit hydro[] = {OnSquareCentre(Deposit{200, 200, 2, 2}, CELL, HYDRO_SQUARES)};
	auto onHydro = [&](float x, float z) {
		float sx = 0, sz = 0;
		SnapKind(x, z, 3, 3, 0, CELL, true, sx, sz);
		return Find(hydro, Around(sx, sz, FootprintHalf(3, 3, 0)), CELL) >= 0;
	};
	KT1_CHECK(hydro[0].x == 204 && onHydro(204, 204) && onHydro(201, 207));
	KT1_CHECK(!onHydro(199, 204) && !onHydro(209, 204));
}

// PARITY: UEB1103_unit.bp 115 to 118 and UEB1105_unit.bp 110 to 113: skirt 2, offset -0.5 for both, so a storage stands flush at every
// side. Neither gives a footprint: it is the size rounded up, 0.75 and 1, so 1 (faf-re entity/REntityBlueprint.cpp 119 to 122, 167 to 172)
// An extractor's order must nest its footprint with the deposit (faf-re resource/CSimResources.cpp 220 to 244)
KT1_CASE("BLD-SNAP-DEPOSIT", "a map's deposit stands on a square's centre; one extractor site fits it, and storages stand skirt to skirt around it") {
	constexpr float CELL = 16, SKIRT = 16;
	// as our maps write one: the centre of a 16-elmo cell. PARITY: 952 and 184 are 119 and 23 squares; the low edges 118.5 and 22.5 are
	// ties and go to the even lines 118 and 22, so the centres are 948 and 180 (faf-re resource/CSimResources.cpp 18 to 30)
	const Deposit small = OnSquareCentre(Deposit{952, 184}, CELL, MASS_SQUARES);
	KT1_CHECK(small.x == 948 && small.z == 180 && small.nx == 1 && small.nz == 1);
	float ox = 0, oz = 0;
	SnapKind(952, 184, 1, 1, 0, CELL, true, ox, oz);
	KT1_CHECK(ox == small.x && oz == small.z);                       // an order at the map's own point builds on it
	const Deposit same = OnSquareCentre(small, CELL, MASS_SQUARES);
	KT1_CHECK(same.x == small.x && same.z == small.z);               // one that stands there stays
	const Deposit loose = OnSquareCentre(Deposit{945, 190}, CELL, MASS_SQUARES);   // no size: the cell that holds the point, as before
	KT1_CHECK(loose.x == small.x && loose.z == small.z);
	const Deposit points[] = {small};
	int fits = 0;
	for (float x = 930; x < 980; x += 1) {
		float bx = 0, bz = 0;
		SnapKind(x, small.z, 1, 1, 0, CELL, true, bx, bz);
		if (Find(points, Around(bx, bz, FootprintHalf(1, 1, 0)), CELL) < 0) continue;
		++fits;
		KT1_CHECK(bx == small.x && bz == small.z);
	}
	KT1_CHECK_EQ(fits, 9);                                            // PARITY: ties to the even line (faf-re sim/STIMap.cpp 3209 to 3217): 118 is even, so both ends of the square, 944 and 952, are its own
	const Rect block = Around(small.x, small.z, FootprintHalf(1, 1, 0)), skirt = Site(small.x, small.z, SKIRT / 2);
	for (const auto& [dx, dz] : {std::pair{-1, 0}, {1, 0}, {0, -1}, {0, 1}}) {
		float bx = 0, bz = 0;
		SnapKind(small.x + dx * SKIRT, small.z + dz * SKIRT, 1, 1, 0, CELL, true, bx, bz);
		KT1_CHECK(bx == small.x + dx * SKIRT && bz == small.z + dz * SKIRT);
		KT1_CHECK(!SiteClash(Around(bx, bz, FootprintHalf(1, 1, 0)), Site(bx, bz, SKIRT / 2), block, skirt));
	}
	// a radar (footprint 1, skirt 2) and a point defence (1, 1) snap alike
	float rx = 0, rz = 0;
	SnapKind(1001, 1001, 1, 1, 0, CELL, true, rx, rz);
	KT1_CHECK(rx == 1004 && rz == 1004);
}

KT1_CASE("BLD-004-ORDER", "the check gives one reason in BLD-004 R6 order: list, map, terrain, slope, structure, deposit") {
	Kind k;
	k.structure = true;
	k.layers.land = true;
	k.variation = 16;
	k.surfaceDepth = 8;
	SiteValues v;
	v.mapX = v.mapZ = 1024;
	auto flat = [](float, float) { return 10.0f; };
	auto none = [](float, float) { return false; };
	auto yes = [](DepositKind, float, float, float, float, bool) { return true; };
	auto no = [](DepositKind, float, float, float, float, bool) { return false; };
	float bx = 0, bz = 0;
	KT1_CHECK(CheckSite(k, 200, 200, 0, true, v, flat, none, no, bx, bz) == Reason::NONE);
	KT1_CHECK_EQ(bx, 200.0f);
	KT1_CHECK(CheckSite(k, 200, 200, 0, false, v, flat, none, no, bx, bz) == Reason::NOT_LISTED);
	KT1_CHECK(CheckSite(k, 4, 200, 0, true, v, flat, none, no, bx, bz) == Reason::OUTSIDE_MAP);   // as ordered: x1 < 0
	auto sea = [](float, float) { return -50.0f; };
	KT1_CHECK(CheckSite(k, 200, 200, 0, true, v, sea, none, no, bx, bz) == Reason::WRONG_TERRAIN);
	auto ramp = [](float x, float) { return 4 * x; };   // samples at 196 and 204: 32 elmos apart, over the 16 allowed
	KT1_CHECK(CheckSite(k, 200, 200, 0, true, v, ramp, none, no, bx, bz) == Reason::TOO_STEEP);
	auto taken = [](float, float) { return true; };
	KT1_CHECK(CheckSite(k, 200, 200, 0, true, v, flat, taken, yes, bx, bz) == Reason::OVERLAPS);   // before the deposit
	KT1_CHECK(CheckSite(k, 200, 200, 0, true, v, flat, none, no, bx, bz) == Reason::NONE);         // not a deposit kind
	KT1_CHECK(CheckSite(k, 200, 200, 0, true, v, flat, none, yes, bx, bz) == Reason::ON_DEPOSIT);  // other kinds may not sit on one
	k.deposit = DepositKind::MASS;
	KT1_CHECK(CheckSite(k, 200, 200, 0, true, v, flat, none, no, bx, bz) == Reason::NO_DEPOSIT);
	KT1_CHECK(CheckSite(k, 200, 200, 0, true, v, flat, none, yes, bx, bz) == Reason::NONE);
	Kind skirted = k;                                       // PARITY:FLATTEN-4: CheckSite refuses on the ring alone
	skirted.deposit = DepositKind::NONE;
	skirted.variation = 8;                                  // elmos: 1 map unit
	skirted.skirtX = skirted.skirtZ = 32;
	auto lip = [](float x, float) { return x > 220 ? 30.0f : 10.0f; };   // flat skirt, steep ring at x 224
	KT1_CHECK(CheckSite(skirted, 200, 200, 0, true, v, flat, none, no, bx, bz) == Reason::NONE);
	KT1_CHECK(CheckSite(skirted, 200, 200, 0, true, v, lip, none, no, bx, bz) == Reason::TOO_STEEP);
	skirted.layers.water = true;                            // a floating site over a sloped seabed is not refused
	auto seabed = [](float x, float) { return x > 220 ? -30.0f : -10.0f; };
	KT1_CHECK(CheckSite(skirted, 200, 200, 0, true, v, seabed, none, no, bx, bz) != Reason::TOO_STEEP);
	Kind mobile;
	KT1_CHECK(CheckSite(mobile, -5, -5, 0, false, v, sea, taken, no, bx, bz) == Reason::NONE);    // not a structure: never refused
	KT1_CHECK(std::string(ReasonText(Reason::OVERLAPS)) == "overlaps structure");
	KT1_CHECK(std::string(ReasonText(Reason::ON_DEPOSIT)) == "on a deposit");
}

// BLD-002 v3, cases M to P: a plain of height 10 map units, a skirt of 4 by 4 squares, limit 1 map unit (8 elmos)
namespace {
Reason SlopeOf(bool levels, float at, float height, int facing = 0, float skirtX = 32) {
	Kind k;
	k.structure = k.fine = k.layers.land = true;
	k.xsize = k.zsize = 2;
	k.variation = 8;
	k.skirtX = skirtX;
	k.skirtZ = 32;
	k.levels = levels;
	SiteValues v;
	v.mapX = v.mapZ = 1024;
	const auto ground = [=](float x, float z) { return x == at && z == 200 ? height : 80.0f; };   // one terrain point differs
	float bx = 0, bz = 0;
	return CheckSite(k, 200, 200, facing, true, v, ground, [](float, float) { return false; },
		[](DepositKind, float, float, float, float, bool) { return false; }, bx, bz);
}
} // namespace

KT1_CASE("BLD-002-M", "BLD-002 v3 R3a: a kind that levels is not refused for steep ground under its skirt") {
	KT1_CHECK(SlopeOf(true, 200, 104) == Reason::NONE);
	KT1_CHECK(SlopeOf(true, 216, 104) == Reason::NONE);             // the skirt's edge is still under the skirt
}

KT1_CASE("BLD-002-N", "BLD-002 v3 R3a: a kind that levels is refused when the ring one square outside the skirt is steep") {
	KT1_CHECK(SlopeOf(true, 224, 97) == Reason::TOO_STEEP);
	KT1_CHECK(SlopeOf(true, 224, 96) == Reason::NONE);              // exactly the limit: the kind's own and one map unit
	KT1_CHECK(SlopeOf(true, 232, 104) == Reason::NONE);             // two squares outside
}

// BLD-002-LOOSE (owner 2027-01-01): the original measures from the next whole height step above the lowest point, so one bump passed on one
// plateau and was refused on another a little higher. Ours gives every plateau the original's best case
KT1_CASE("BLD-002-LOOSE", "a levelling kind: the same bump gives the same answer on every height, and nothing the original takes is refused") {
	const Rect ring{84, 84, 116, 116};
	for (const float limit : {8.0f, 8.8f, 9.6f}) {                  // 1, 1.1 and 1.2 map units
		for (int low = -40; low <= 40; ++low) {                     // plateaus half an elmo apart, above and below a whole step
			const float base = 200.0f + 0.5f * static_cast<float>(low);
			const auto bump = [&](float rise) { return [=](float x, float) { return x < 100 ? base : base + rise; }; };
			KT1_CHECK(TestRing(bump(limit + 7.9f), ring, 8, limit, 8.0f));
			KT1_CHECK(!TestRing(bump(limit + 8.1f), ring, 8, limit, 8.0f));
			for (float rise = 0; rise <= 24; rise += 0.5f) {
				for (const float datum : {0.0f, 4.0f}) {            // the original's steps, wherever a map's water line puts them
					const float pivot = std::ceil((base + datum) / 8.0f) * 8.0f - datum;
					if (std::max(base + rise - pivot, pivot - base) <= limit) KT1_CHECK(TestRing(bump(rise), ring, 8, limit, 8.0f));
				}
			}
		}
	}
	KT1_CHECK(TestArea([](float x, float) { return x < 100 ? 80.0f : 88.0f; }, ring, 8, 8.0f));
	KT1_CHECK(!TestArea([](float x, float) { return x < 100 ? 80.0f : 88.5f; }, ring, 8, 8.0f));   // a kind that does not level keeps its own limit
}

KT1_CASE("BLD-002-O", "BLD-002 v3 R3b: a kind that does not level is refused for steep ground under its skirt, edges included") {
	KT1_CHECK(SlopeOf(false, 200, 104) == Reason::TOO_STEEP);
	KT1_CHECK(SlopeOf(false, 216, 92) == Reason::TOO_STEEP);
	KT1_CHECK(SlopeOf(false, 216, 88) == Reason::NONE);             // exactly the limit
	KT1_CHECK(SlopeOf(false, 216, 92, 1, 16) == Reason::TOO_STEEP); // 2 by 4 squares, turned: x 216 is inside
	KT1_CHECK(SlopeOf(false, 216, 92, 0, 16) == Reason::NONE);      // not turned: outside
}

KT1_CASE("BLD-002-P", "BLD-002 v3 R3b: a kind that does not level is not refused for a steep ring outside its skirt") {
	KT1_CHECK(SlopeOf(false, 224, 92) == Reason::NONE);
	DefFacts d;                                                     // the unit def's flag reaches the kind
	KT1_CHECK(MakeKind(d, PlacementConfig{}).levels);
	d.levels = false;
	KT1_CHECK(!MakeKind(d, PlacementConfig{}).levels);
}

// PARITY: faf-re sim/STIMap.cpp 3555 to 3590 (a kind that levels: the ring) and 3503 to 3524 (one that does not: the area). A skirt of
// 2 squares round a footprint of 1 at 204 is [24.5, 26.5] squares: both edges lose the half, so 24 and 26; the ring is 23 and 27
KT1_CASE("BLD-002-HALF", "a skirt that ends on half squares is tested on whole height points: its edges without their fraction") {
	const auto at = [&testCase](bool levels, float steep) {
		Kind k;
		k.structure = k.fine = k.layers.land = true;
		k.xsize = k.zsize = 1;
		k.variation = 8;
		k.skirtX = k.skirtZ = k.placeX = k.placeZ = 16;
		k.levels = levels;
		SiteValues v;
		v.mapX = v.mapZ = 1024;
		float bx = 0, bz = 0;
		const Reason why = CheckGround(k, 203, 203, 0, v, [=](float x, float) { return x == steep ? 104.0f : 80.0f; }, bx, bz);   // one line of points differs
		KT1_CHECK(bx == 204 && bz == 204);
		return why;
	};
	for (const float line : {184.0f, 216.0f}) KT1_CHECK(at(true, line) == Reason::TOO_STEEP);                      // squares 23 and 27
	for (const float line : {176.0f, 188.0f, 220.0f, 224.0f}) KT1_CHECK(at(true, line) == Reason::NONE);           // beyond, and half way between points
	for (const float line : {192.0f, 200.0f, 208.0f}) KT1_CHECK(at(false, line) == Reason::TOO_STEEP);             // squares 24 to 26
	for (const float line : {184.0f, 196.0f, 212.0f, 216.0f}) KT1_CHECK(at(false, line) == Reason::NONE);
}

// BLD-002 v3 R3 beyond the cases of the text: a kind of 2 by 2 squares with a skirt of 4 by 4 and a limit of 1 map unit
namespace {
constexpr float MAP = 1024;
constexpr Reason DIFFER = Reason::NOT_LISTED;   // the preview and the order do not agree: no case expects it
Kind SlopeKind(bool levels) {
	Kind k;
	k.structure = k.fine = true;
	k.layers.land = true;
	k.xsize = k.zsize = 2;
	k.variation = 8;
	k.skirtX = k.skirtZ = k.placeX = k.placeZ = 32;
	k.levels = levels;
	return k;
}
template<class HeightAt>
Reason GroundOf(const Kind& k, float x, float z, HeightAt&& ground) {
	SiteValues v;
	v.mapX = v.mapZ = MAP;
	const auto clamped = [&](float hx, float hz) { return ground(std::clamp(hx, 0.0f, MAP), std::clamp(hz, 0.0f, MAP)); };   // as CGround reads
	float bx = 0, bz = 0;
	const Reason preview = CheckGround(k, x, z, 0, v, clamped, bx, bz);
	const Reason order = CheckSite(k, x, z, 0, true, v, clamped, [](float, float) { return false; },   // nothing in the way
		[](DepositKind, float, float, float, float, bool) { return false; }, bx, bz);
	return order == preview ? order : DIFFER;
}
} // namespace

KT1_CASE("BLD-002-R3-OPPOSITE", "BLD-002 v3 R3: one ground, opposite answers: steep inside the skirt against steep on the ring outside it") {
	const auto inside = [](float x, float z) { return std::fabs(x - 200) < 4 && std::fabs(z - 200) < 4 ? 104.0f : 80.0f; };
	const auto ring = [](float x, float z) { return x > 220 && std::fabs(z - 200) < 28 ? 104.0f : 80.0f; };
	KT1_CHECK(GroundOf(SlopeKind(true), 200, 200, inside) == Reason::NONE);
	KT1_CHECK(GroundOf(SlopeKind(false), 200, 200, inside) == Reason::TOO_STEEP);
	KT1_CHECK(GroundOf(SlopeKind(true), 200, 200, ring) == Reason::TOO_STEEP);
	KT1_CHECK(GroundOf(SlopeKind(false), 200, 200, ring) == Reason::NONE);
}

KT1_CASE("BLD-002-R3-LIMIT", "BLD-002 v3 R3: exactly the limit is allowed; the ring of a kind that levels may span one map unit more (BLD-002-LOOSE)") {
	const auto low = [](float at, float height) { return [=](float x, float z) { return x == at && z == 200 ? height : 80.0f; }; };
	KT1_CHECK(GroundOf(SlopeKind(true), 200, 200, low(224, 72)) == Reason::NONE);          // 8 apart
	KT1_CHECK(GroundOf(SlopeKind(true), 200, 200, low(224, 64)) == Reason::NONE);          // 16 apart: 8 and one map unit
	KT1_CHECK(GroundOf(SlopeKind(true), 200, 200, low(224, 63.5f)) == Reason::TOO_STEEP);
	KT1_CHECK(GroundOf(SlopeKind(false), 200, 200, low(216, 72)) == Reason::NONE);
	KT1_CHECK(GroundOf(SlopeKind(false), 200, 200, low(216, 71.5f)) == Reason::TOO_STEEP); // nothing more for the area
}

KT1_CASE("BLD-002-R3-EDGE", "BLD-002 v3 R3: a skirt that ends at the map's edge reads the edge for the ring beyond it; a skirt over the edge is refused") {
	const auto flat = [](float, float) { return 80.0f; };
	for (const bool levels: {true, false}) {
		KT1_CHECK(GroundOf(SlopeKind(levels), 16, 200, flat) == Reason::NONE);              // the skirt is 0 to 32
		KT1_CHECK(GroundOf(SlopeKind(levels), MAP - 16, 200, flat) == Reason::NONE);
		KT1_CHECK(GroundOf(SlopeKind(levels), 200, MAP - 16, flat) == Reason::NONE);
		KT1_CHECK(GroundOf(SlopeKind(levels), 8, 200, flat) == Reason::OUTSIDE_MAP);        // the skirt starts at -8
		KT1_CHECK(GroundOf(SlopeKind(levels), MAP - 8, 200, flat) == Reason::OUTSIDE_MAP);
		// a steep point on the edge itself: under the skirt, and read again as the ring one square outside the map
		KT1_CHECK(GroundOf(SlopeKind(levels), 16, 200, [](float x, float z) { return x == 0 && z == 200 ? 100.0f : 80.0f; }) == Reason::TOO_STEEP);
	}
}

KT1_CASE("BLD-002-R3-WATER", "BLD-002 v3 R3: steep ground takes away land and sea floor, never the water surface or the depth") {
	const auto spike = [](float base, float at) { return [=](float x, float z) { return x == at && z == 200 ? base + 20 : base; }; };
	for (const bool levels: {true, false}) {
		const float at = levels ? 224.0f : 216.0f;
		Kind k = SlopeKind(levels);
		KT1_CHECK(GroundOf(k, 200, 200, spike(80, at)) == Reason::TOO_STEEP);
		KT1_CHECK(GroundOf(k, 200, 200, spike(-80, at)) == Reason::WRONG_TERRAIN);          // before the slope (R6)
		k.layers.seaFloor = true;
		KT1_CHECK(GroundOf(k, 200, 200, spike(-80, at)) == Reason::TOO_STEEP);
		KT1_CHECK(GroundOf(k, 200, 200, spike(-80, 400)) == Reason::NONE);
		k.layers.seaFloor = false;
		k.layers.water = true;
		k.surfaceDepth = 8;
		KT1_CHECK(GroundOf(k, 200, 200, spike(-80, at)) == Reason::NONE);
		KT1_CHECK(GroundOf(k, 200, 200, spike(80, at)) == Reason::TOO_STEEP);               // on land the limit holds
		k.layers = {};
		k.layers.sub = true;
		KT1_CHECK(GroundOf(k, 200, 200, spike(-80, at)) == Reason::NONE);
	}
}

KT1_CASE("BP1A-SKIRT-WATER", "a land building is refused with water under its skirt alone, a floating one with a shoal there (faf-re STIMap.cpp 3683 to 3692)") {
	// the footprint is 192 to 208, the skirt 184 to 216, the ring of a kind that levels 176 to 224
	const auto shore = [](float from, float land, float sea) { return [=](float x, float) { return x >= from ? sea : land; }; };
	for (const bool levels: {true, false}) {
		const float edge = levels ? 224.0f : 216.0f;                                        // the last point that counts
		Kind k = SlopeKind(levels);
		k.variation = 1000;                                                                 // the water alone decides
		KT1_CHECK(GroundOf(k, 200, 200, shore(edge, 4, -1)) == Reason::WRONG_TERRAIN);
		KT1_CHECK(GroundOf(k, 200, 200, shore(edge + 8, 4, -1)) == Reason::NONE);           // one square further out
		KT1_CHECK(GroundOf(k, 200, 200, shore(edge, 4, 0)) == Reason::NONE);                // at the water line, not under it
		k.layers.water = true;                                                              // on land or afloat: a site half on each is neither
		KT1_CHECK(GroundOf(k, 200, 200, shore(edge, 4, -1)) == Reason::WRONG_TERRAIN);
		k.layers = {};
		k.layers.water = true;
		k.surfaceDepth = 12;
		KT1_CHECK(GroundOf(k, 200, 200, shore(edge, -30, -11)) == Reason::WRONG_TERRAIN);
		KT1_CHECK(GroundOf(k, 200, 200, shore(edge, -30, -12)) == Reason::NONE);            // exactly its depth
		KT1_CHECK(GroundOf(k, 200, 200, shore(edge + 8, -30, 5)) == Reason::NONE);
	}
	Kind bare = SlopeKind(true);                                                            // no skirt: the footprint alone, as before
	bare.skirtX = bare.skirtZ = 0;
	KT1_CHECK(GroundOf(bare, 200, 200, shore(216, 4, -1)) == Reason::NONE);
}

KT1_CASE("BLD-002-R3-PREVIEW", "BLD-002 v3: over a hill, a shore and the map's edges the preview and the order give one answer at every site") {
	const auto hill = [](float x, float z) { return 60.0f * std::sin(x / 90.0f) * std::cos(z / 70.0f) + 20.0f; };
	int refused = 0, allowed = 0, differ = 0;
	for (const bool levels: {true, false}) {
		Kind k = SlopeKind(levels);
		k.layers.seaFloor = levels;
		k.variation = 16;
		for (float z = 8; z < MAP; z += 40)
			for (float x = 8; x < MAP; x += 40) {
				const Reason r = GroundOf(k, x, z, hill);
				++(r == DIFFER ? differ : r == Reason::NONE ? allowed : refused);
			}
	}
	KT1_CHECK_EQ(differ, 0);
	KT1_CHECK(refused > 0 && allowed > 0);
}

KT1_CASE("BLD-002-KINDS", "a kind's layers from build_on (seabed is the sea floor), else the engine's flags; variation and surface depth") {
	PlacementConfig c;                      // default_ground_variation 1 (map units; PARITY:FLATTEN-4)
	DefFacts d;
	d.buildOn = "land,seabed";
	Kind k = MakeKind(d, c);
	KT1_CHECK(k.structure && k.layers.land && k.layers.seaFloor && !k.layers.water);
	KT1_CHECK_EQ(k.variation, 8.0f);        // the default, 1 map unit (PARITY:FLATTEN-4)
	KT1_CHECK_EQ(k.surfaceDepth, 0.0f);     // no global minimum (audit-placement-rules)
	d.buildOn.clear();
	d.floatOnWater = true;
	d.minWaterDepth = 33;                   // a naval factory, deeper than 2 map units
	d.maxGroundVariation = "2.5";
	k = MakeKind(d, c);
	KT1_CHECK(!k.layers.land && k.layers.water && !k.layers.seaFloor);
	KT1_CHECK_EQ(k.variation, 20.0f);
	KT1_CHECK_EQ(k.surfaceDepth, 33.0f);
	d.maxGroundVariation = "unlimited";
	KT1_CHECK(MakeKind(d, c).variation > 1e30f);
	d.maxGroundVariation = "";
	d.needsPoint = true;                    // a mass deposit kind: no slope limit
	KT1_CHECK(MakeKind(d, c).variation > 1e30f && MakeKind(d, c).deposit == DepositKind::MASS);
	d.needsPoint = false;
	d.needsHydrocarbon = true;              // a hydrocarbon kind: no slope limit either
	KT1_CHECK(MakeKind(d, c).variation > 1e30f && MakeKind(d, c).deposit == DepositKind::HYDROCARBON);
	d.needsPoint = true;                    // a def asking for both: mass wins
	KT1_CHECK(MakeKind(d, c).deposit == DepositKind::MASS);
	DefFacts mover;
	mover.canMove = true;
	KT1_CHECK(!MakeKind(mover, c).structure);
	const SiteValues v = MakeSiteValues(c, 2048, 1024);
	KT1_CHECK(v.mapX == 2048 && v.cell == 16);
}

// PARITY: faf-re resource/CSimResources.cpp 220 to 244, 304 to 331; sim/STIMap.cpp 3693 to 3720
KT1_CASE("EC2-DEPOSIT-OVERLAP", "an extractor's footprint and the deposit lie one inside the other, a partial overlap is not enough; any overlap of another structure's skirt with the grown deposit refuses it, touching it does not") {
	constexpr float CELL = 16, SQ = 8;
	const Deposit mass[] = {{204, 204, 1, 1}}, hydro[] = {{204, 204, 2, 2}};
	const auto footprint = [](float off, int n) { return Around(204 + off, 204, FootprintHalf(n, n, 0)); };
	KT1_CHECK(Find(mass, footprint(0, 1), CELL) == 0 && Find(hydro, footprint(0, 3), CELL) == 0);
	KT1_CHECK(Find(mass, footprint(0, 3), CELL) == 0);                   // the deposit inside the footprint
	KT1_CHECK(Find(mass, footprint(SQ, 1), CELL) < 0 && Find(mass, footprint(SQ, 2), CELL) < 0);
	for (const float off: {-3 * SQ, -2 * SQ, -SQ, SQ, 2 * SQ, 3 * SQ}) KT1_CHECK(Find(hydro, footprint(off, 3), CELL) < 0);
	// a skirt of 2 and one of 8 squares: the last site that overlaps by half a square, then the one that touches
	const auto over = [&](std::span<const Deposit> all, int squares, float halfSkirt, float off) {
		return SkirtOver(all, Around(204 + off, 204, {halfSkirt, halfSkirt}), CELL, squares) && SkirtOver(all, Around(204, 204 - off, {halfSkirt, halfSkirt}), CELL, squares);
	};
	for (const float half: {SQ, 4 * SQ}) {
		KT1_CHECK(over(mass, MASS_SQUARES, half, 0) && over(mass, MASS_SQUARES, half, half + SQ / 2) && !over(mass, MASS_SQUARES, half, half + SQ));
		KT1_CHECK(over(hydro, HYDRO_SQUARES, half, 0) && over(hydro, HYDRO_SQUARES, half, half + 2.5f * SQ) && !over(hydro, HYDRO_SQUARES, half, half + 3 * SQ));
	}
	// through the whole check: a fine 5 by 5 kind with a skirt of 8, judged where it is built and not where its skirt would snap
	Kind k;
	k.structure = k.fine = true;
	k.layers.land = true;
	k.variation = 32;
	k.xsize = k.zsize = 5;
	k.skirtX = k.skirtZ = 64;
	SiteValues v;
	v.mapX = v.mapZ = 1024;
	const auto check = [&](float x) {
		float bx = 0, bz = 0;
		return CheckSite(k, x, 204, 0, true, v, [](float, float) { return 10.0f; }, [](float, float) { return false; },
			[&](DepositKind, float px, float pz, float hx, float hz, bool) { return SkirtOver(mass, Around(px, pz, {hx, hz}), CELL, MASS_SQUARES); }, bx, bz);
	};
	KT1_CHECK(check(204 + 4 * SQ) == Reason::ON_DEPOSIT && check(204 - 4 * SQ) == Reason::ON_DEPOSIT);
	KT1_CHECK(check(204 + 5 * SQ) == Reason::NONE && check(204 - 5 * SQ) == Reason::NONE);
	k.skirtX = k.skirtZ = 0;                 // a naval factory: its skirt is only the placement rectangle
	k.placeX = k.placeZ = 64;
	KT1_CHECK(check(204 + 4 * SQ) == Reason::ON_DEPOSIT && check(204 + 5 * SQ) == Reason::NONE);
}

KT1_CASE("BLD-001-R7-DEPOSITS", "a deposit kind needs its own type: hydrocarbon spots for a hydrocarbon kind, mass points for an extractor") {
	PlacementConfig c;
	DefFacts d;
	d.needsHydrocarbon = true;
	d.maxGroundVariation = "2.5";
	d.xsize = 3;
	d.zsize = 3;
	Kind k = MakeKind(d, c);
	KT1_CHECK(k.structure && k.deposit == DepositKind::HYDROCARBON && k.variation > 1e30f);   // 3 by 3: half 12
	SiteValues v;
	v.mapX = v.mapZ = 1024;
	const std::vector<Deposit> hydro{{200, 200}};   // one 16-elmo cell: 192 to 208
	const std::vector<Deposit> mass{{408, 200}};
	const auto spot = [&](DepositKind want, float x, float z, float hx, float hz, bool fine) {
		if (want == DepositKind::NONE)
			return SkirtOver(mass, Around(x, z, Half{hx, hz}), 16, MASS_SQUARES) || SkirtOver(hydro, Around(x, z, Half{hx, hz}), 16, HYDRO_SQUARES);
		float sx = 0, sz = 0;
		Snap(x, z, Half{hx, hz}, 16, fine, sx, sz);
		const Rect r = Around(sx, sz, Half{hx, hz});
		const bool onHydro = Find(hydro, r, 16) >= 0;
		if (want == DepositKind::HYDROCARBON) return onHydro;
		const bool onMass = Find(mass, r, 16) >= 0;
		return onMass;
	};
	const auto flat = [](float, float) { return 10.0f; };
	const auto ramp = [](float x, float) { return 4 * x; };
	const auto none = [](float, float) { return false; };
	float bx = 0, bz = 0;
	KT1_CHECK(CheckSite(k, 200, 200, 0, true, v, flat, none, spot, bx, bz) == Reason::NONE);
	KT1_CHECK(CheckSite(k, 232, 200, 0, true, v, flat, none, spot, bx, bz) == Reason::NO_DEPOSIT);
	KT1_CHECK(CheckSite(k, 408, 200, 0, true, v, flat, none, spot, bx, bz) == Reason::NO_DEPOSIT);   // a mass spot is not a hydrocarbon one
	KT1_CHECK(CheckSite(k, 200, 200, 0, true, v, ramp, none, spot, bx, bz) == Reason::NONE);         // a deposit waives the slope
	Kind ordinary = k;
	ordinary.deposit = DepositKind::NONE;
	ordinary.variation = 32;
	KT1_CHECK(CheckSite(ordinary, 200, 200, 0, true, v, ramp, none, spot, bx, bz) == Reason::TOO_STEEP);
	KT1_CHECK(CheckSite(ordinary, 200, 200, 0, true, v, flat, none, spot, bx, bz) == Reason::ON_DEPOSIT);
	KT1_CHECK(CheckSite(ordinary, 408, 200, 0, true, v, flat, none, spot, bx, bz) == Reason::ON_DEPOSIT);   // either kind
	Kind extractor = ordinary;
	extractor.deposit = DepositKind::MASS;
	extractor.variation = std::numeric_limits<float>::infinity();
	KT1_CHECK(CheckSite(extractor, 200, 200, 0, true, v, flat, none, spot, bx, bz) == Reason::NO_DEPOSIT);   // a hydrocarbon spot is not a mass one
	KT1_CHECK(CheckSite(extractor, 408, 200, 0, true, v, flat, none, spot, bx, bz) == Reason::NONE);
}

KT1_CASE("MAP-001-H-PROPS", "map_props: a fixed prop only as a site's clearing; energy-only only once energy is paid; an empty fixed prop's step") {
	KT1_CHECK(PropReclaim(true, 0, 0, false, true) == PropOrder::FIXED);           // H1: a player's reclaim of a fixed prop
	KT1_CHECK(PropReclaim(true, 0, 0, true, false) == PropOrder::ALLOW);           // H4: the site's clearing
	KT1_CHECK(PropReclaim(false, 5, 0, false, false) == PropOrder::ALLOW);         // H2: an ordinary prop
	KT1_CHECK(PropReclaim(false, 0, 5, false, false) == PropOrder::ENERGY_ONLY);   // E1: energy only, mass paid only
	KT1_CHECK(PropReclaim(false, 0, 5, false, true) == PropOrder::ALLOW);          // E2: once feature energy is paid
	KT1_CHECK(PropReclaim(true, 0, 5, false, true) == PropOrder::FIXED);           // fixed before energy-only
	KT1_CHECK(PropStepDestroys(true, 0, 0, -1));                                   // H6: a clearing step on an empty fixed prop
	KT1_CHECK(!PropStepDestroys(false, 5, 0, -1));                                 // H7: an ordinary prop is left to the economy
	KT1_CHECK(!PropStepDestroys(true, 0, 0, 0.5f));                                // a build step (part >= 0)
	KT1_CHECK(!PropStepDestroys(true, 0, 1, -1));                                  // a fixed prop with energy in it
}

KT1_CASE("STAND-SPOT", "BLD-005 R7: the builder stands in the first free ring round the site, clear of the skirt grown by a square") {
	const Rect skirt{92, 92, 108, 108};   // a T1 power generator's 2 x 2 square skirt round (100, 100)
	const Half unit{4, 4};                // a 1 x 1 square engineer
	const auto open = [](float, float) { return true; };
	float x = 0, z = 0;
	// from the site centre (boxed in): ring 3 is the first clear of the grown skirt; the first nearest in ring order wins
	KT1_CHECK(StandSpot(skirt, 8, unit, 100, 100, 100, 100, 8, 900, open, x, z) && x == 76 && z == 100);
	// from the east: the nearest spot of that ring
	KT1_CHECK(StandSpot(skirt, 8, unit, 100, 100, 130, 101, 8, 900, open, x, z) && x == 124 && z == 100);
	// the east blocked (a structure): the nearest free spot of the same ring, not a farther ring
	const auto west = [](float px, float) { return px <= 110; };
	KT1_CHECK(StandSpot(skirt, 8, unit, 100, 100, 130, 101, 8, 900, west, x, z) && x == 108 && z == 124);
	// nothing free within the tests
	const auto none = [](float, float) { return false; };
	KT1_CHECK(!StandSpot(skirt, 8, unit, 100, 100, 100, 100, 8, 60, none, x, z));
}

KT1_CASE("STAND-HELD", "builders ordered to one site from one side each get a spot of their own") {
	const Rect skirt{92, 92, 108, 108};
	const Half unit{8, 8};
	std::vector<Rect> held;
	for (int n = 0; n < 10; ++n) {
		float x = 0, z = 0;
		const auto open = [&](float px, float pz) { return !SpotHeld(px, pz, unit, held); };
		KT1_CHECK(StandSpot(skirt, 8, unit, 96, 96, 400, 100, 8, 900, open, x, z));
		for (const Rect& r: held) KT1_CHECK(!Overlap(Around(x, z, unit), r));
		held.push_back(Around(x, z, unit));
	}
	KT1_CHECK(SpotHeld(held[0].x1 + 8, held[0].z1 + 8, unit, held) && !SpotHeld(400, 400, unit, held));
}

KT1_CASE("STAND-NEAR-SIDE", "a commander, two squares wide, stands on the side of a factory it comes from, not at a corner (measured 2026-12-25: 6.4 from the middle)") {
	const auto open = [](float, float) { return true; };
	const Half unit{8, 8};
	for (const float mid: {232.5f, 233.5f}) {   // the original's site was on an even square (338.5, 828.5), as the first of these
		const bool even = mid == 232.5f;
		const float c = mid * 8, ring = SnapSquareLine(c, 2);
		const Rect skirt{c - 32, c - 32, c + 32, c + 32};   // a land factory's 8 x 8 squares
		for (const auto& from: {Half{-256, 0}, Half{256, 0}, Half{0, -256}, Half{0, 256}}) {
			if (!even && from.x + from.z > 0)
				continue;   // on an odd square the first ring is clear on its low sides only, in the original too
			float x = 0, z = 0;
			KT1_CHECK(StandSpot(skirt, 8, unit, ring, ring, c + from.x, c + from.z, 8, 900, open, x, z));
			const float ahead = from.x != 0 ? (x - c) * from.x / 256 : (z - c) * from.z / 256;
			const float beside = from.x != 0 ? z - c : x - c;
			KT1_CHECK(ahead >= 5 * 8 && ahead <= 6.5f * 8 && beside * beside <= 16);
			KT1_CHECK(!Overlap(Around(x, z, unit), skirt));
		}
	}
	KT1_CHECK(SnapSquareLine(232.5f * 8, 2) == 233 * 8 && SnapSquareLine(233.5f * 8, 2) == 233 * 8);   // ties to the even low edge
}

KT1_CASE("STAND-MEND-NEAR", "an engineer of one cell that walks to a generator stands in front of it from every side, 3 from its middle, not at a corner") {
	const auto open = [](float, float) { return true; };
	const Half unit{4, 4};
	const float c = 200.5f * 8, ring = SnapSquareLine(c, 1);   // a generator of one cell, its skirt 2 x 2 (UEB1101_unit.bp:93-96)
	const Rect skirt{c - 8, c - 8, c + 8, c + 8};
	KT1_CHECK_EQ(ring, c);
	for (const auto& from: {Half{-112, 0}, Half{112, 0}, Half{0, -112}, Half{0, 112}}) {
		float x = 0, z = 0;
		KT1_CHECK(StandSpot(skirt, 8, unit, ring, ring, c + from.x, c + from.z, 8, 900, open, x, z));
		KT1_CHECK_EQ(x - c, from.x * 24 / 112);
		KT1_CHECK_EQ(z - c, from.z * 24 / 112);
	}
}

KT1_CASE("STAND-LONG-WALK", "a walk to the spot ends only when the builder no longer gets on: 26 map units at 1.7 a second take 15 s, looked at twice a second") {
	const auto walk = [](float speed) {   // elmos walked before 10 s without getting on
		float x = 0, from = 0;
		int since = 0;
		for (int f = 15; f <= 30 * 30 && x < 208; f += 15) {
			x += speed * 8 / 2;
			if (GetsOn((x - from) * (x - from))) { from = x; since = f; }
			if (f - since > 300) break;
		}
		return x;
	};
	KT1_CHECK(walk(1.7f) >= 208);
	KT1_CHECK(walk(0.0f) == 0 && walk(0.1f) < 16);   // stuck in a crowd: given up
}
KT1_CASE("STAND-PASSED", "a flier that crossed its spot between two looks was there; one that passed beside it was not") {
	KT1_CHECK(AtStand(SqGapPassed(-10, 0, 10, 1, 0, 0), false, true, false));
	KT1_CHECK(!AtStand(SqGapPassed(-10, 5, 10, 5, 0, 0), false, true, false));
	KT1_CHECK(SqGapPassed(3, 4, 3, 4, 0, 0) == 25);
}
KT1_CASE("STAND-REACHED", "a walker has reached its spot in its cell, a flier within a quarter of a map unit, or where its flight ended near it (CUnitMotion.cpp:50, 1708)") {
	// a walker goes on until it is in the spot's cell: a square off it stopped 4.15 from a generator it mends, not 3.5 (L23166)
	KT1_CHECK(AtStand(5 * 5, true, false, false) && !AtStand(5 * 5, false, false, false));
	KT1_CHECK(AtStand(8 * 8, false, false, true) && !AtStand(9 * 9, false, false, true));
	KT1_CHECK(AtStand(2 * 2, false, true, false) && !AtStand(3 * 3, true, true, false));
	KT1_CHECK(AtStand(8 * 8, false, true, true) && !AtStand(9 * 9, false, true, true));
}
