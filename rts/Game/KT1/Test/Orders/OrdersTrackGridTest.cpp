/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Core/Orders: the change and structure grids (Grids.h) and the footprint probes (MoveTracking.h, FootprintProbes.h).

#include <algorithm>
#include <map>
#include <string>
#include <vector>

#include "../KT1Test.h"
#include "OrdersTrackFake.h"

#include "Game/KT1/Core/Orders/FootprintProbes.h"

using namespace KT1::Test::Track;

namespace {
	struct Ground final : ProbeWorld {
		std::map<UnitId, UnitPlace> places;
		bool open = true;            // the terrain's answer everywhere
		int asked = 0;

		bool Place(UnitId unit, UnitPlace& out) override {
			const auto it = places.find(unit);
			if (it == places.end())
				return false;
			out = it->second;
			return true;
		}
		bool GroundOpen(int32_t, float, float) override {
			++asked;
			return open;
		}
		void Add(State& s, UnitId unit, int32_t def, float x, float z) {
			places[unit] = {def, x, z, x, z};
			s.structures.Add(unit, x, z);
		}
	};

	std::string Found(const StructureGrid& g, float x, float z, float reach) {
		std::vector<UnitId> out;
		g.Candidates(x, z, reach, out);
		std::sort(out.begin(), out.end());
		std::string s;
		for (const UnitId u: out)
			s += (s.empty() ? "" : " ") + std::to_string(u);
		return s;
	}

	ProbeParams Probes() {
		ProbeParams p = MakeProbeParams(OrdersConfig{}, MAP, MAP);
		p.trig = StdTrig();
		return p;
	}

	// walls on the eight probe points of a unit at (1000, 1000), 16 elmos out
	void Ring(State& s, Ground& g) {
		const float at[8][2] = {{16, 0}, {12, 12}, {0, 16}, {-12, 12}, {-16, 0}, {-12, -12}, {0, -16}, {12, -12}};
		for (int i = 0; i < 8; ++i)
			g.Add(s, 10 + i, WALL, 1000 + at[i][0] * 2, 1000 + at[i][1] * 2);
	}
}

KT1_CASE("ORD-TRK-CHANGE-GRID", "a mark covers every cell its square touches; near asks since a step") {
	ChangeGrid g;
	KT1_CHECK(!g.Near(0, 0, 512, 0));   // not sized yet
	g.Init(4096, 2048, 512, 512);
	KT1_CHECK(!g.Near(1000, 1000, 512, 0));
	g.Mark(1500, 300, 20, 50);
	KT1_CHECK(g.Near(1500, 300, 1, 50));
	KT1_CHECK(!g.Near(1500, 300, 1, 51));
	KT1_CHECK(g.Near(900, 300, 512, 0));      // reaches cell 2
	KT1_CHECK(!g.Near(490, 300, 512, 0));     // cells 0 and 1 only
	KT1_CHECK(!g.Near(1500, 1600, 512, 0));
	// a square over a border marks both cells, and a later mark replaces the step
	g.Mark(1024, 1024, 4, 60);
	KT1_CHECK(g.Near(1000, 1000, 1, 60) && g.Near(1040, 1040, 1, 60));
	g.Mark(1000, 1000, 1, 70);
	KT1_CHECK(g.Near(1000, 1000, 1, 70));
	KT1_CHECK(!g.Near(1040, 1040, 1, 61));
	// off the map the margin keeps it; far outside nothing is marked or found
	g.Mark(-100, -100, 8, 80);
	KT1_CHECK(g.Near(100, 100, 512, 80));
	g.Mark(-5000, 100, 8, 90);
	g.Mark(9000, 9000, 8, 90);
	KT1_CHECK(!g.Near(0, 0, 512, 90));
	KT1_CHECK(!g.Near(-5000, 100, 8, 0));
	g.Mark(4095, 2047, 600, 95);
	KT1_CHECK(g.Near(4095, 2047, 1, 95) && g.Near(4500, 2500, 1, 95));
}

KT1_CASE("ORD-TRK-STRUCTURE-GRID", "units by the cell of their base; add, move, remove; off map held at the edge") {
	StructureGrid g;
	g.Init(4096, 2048, 256, 32);
	g.Add(3, 100, 100);
	g.Add(5, 260, 100);
	g.Add(7, 3000, 1500);
	g.Add(40, 100, 100);   // out of range: ignored
	KT1_CHECK_EQ(Found(g, 100, 100, 1), std::string("3"));
	KT1_CHECK_EQ(Found(g, 250, 100, 10), std::string("3 5"));
	KT1_CHECK_EQ(Found(g, 2900, 1500, 128), std::string("7"));
	g.Add(3, 3000, 1500);
	KT1_CHECK_EQ(Found(g, 100, 100, 1), std::string(""));
	KT1_CHECK_EQ(Found(g, 3000, 1500, 1), std::string("3 7"));
	g.Remove(7);
	g.Remove(7);
	g.Remove(-1);
	KT1_CHECK_EQ(Found(g, 3000, 1500, 1), std::string("3"));
	g.Add(9, -50, 5000);
	KT1_CHECK_EQ(Found(g, -300, 4000, 1), std::string("9"));
}

KT1_CASE("ORD-TRK-FOOTPRINTS", "overlap, yard and footprint tests, and the eight probes round a unit") {
	KT1_CHECK(FootprintsOverlap(0, 0, 7, 7, 22.9f, 0, 16, 16));
	KT1_CHECK(!FootprintsOverlap(0, 0, 7, 7, 23, 0, 16, 16));
	KT1_CHECK(!FootprintsOverlap(0, 0, 7, 7, 0, 23, 16, 16));
	KT1_CHECK(InYard(0, 40, 0, 0, 48, 32));
	KT1_CHECK(!InYard(48, 0, 0, 0, 48, 32));
	KT1_CHECK(!InFootprint(0, 40, 0, 0, 48, 32));
	KT1_CHECK(InFootprint(47, 31, 0, 0, 48, 32));
	const Trig trig = StdTrig();
	float x = 0, z = 0;
	BoxProbe(0, 8, 100, 100, 16, trig, x, z);
	KT1_CHECK(x == 116.0f && z == 100.0f);
	BoxProbe(6, 8, 100, 100, 16, trig, x, z);
	KT1_CHECK(std::fabs(x - 100) < 1e-4f && std::fabs(z - 84) < 1e-4f);
}

KT1_CASE("ORD-TRK-STRUCTURES", "a structure blocks, a factory's yard is open to probes and found by its own test") {
	auto s = NewState();
	Ground g;
	const ProbeParams p = Probes();
	std::vector<UnitId> scratch;
	g.Add(*s, 5, WALL, 1000, 1000);
	g.Add(*s, 6, PLANT, 2000, 1000);
	KT1_CHECK(StructureAt(*s, g, p, 1010, 1000, 7, 7, 1, scratch));
	KT1_CHECK(!StructureAt(*s, g, p, 1010, 1000, 7, 7, 5, scratch));   // itself
	KT1_CHECK(!StructureAt(*s, g, p, 2000, 1000, 7, 7, 1, scratch));
	KT1_CHECK(InFactory(*s, g, p, 1, 2040, 1040, scratch));
	KT1_CHECK(!InFactory(*s, g, p, 1, 2048, 1000, scratch));
	KT1_CHECK(!InFactory(*s, g, p, 1, 1000, 1000, scratch));
	KT1_CHECK(InsideStructure(*s, g, p, 1, 1015, 1000, scratch));
	KT1_CHECK(!InsideStructure(*s, g, p, 1, 1016, 1000, scratch));
	KT1_CHECK(InsideStructure(*s, g, p, 1, 2040, 1000, scratch));
	// the mid point, not the base, is what the radius tests
	g.places[5].midX = 1200;
	KT1_CHECK(!InsideStructure(*s, g, p, 1, 1015, 1000, scratch));
	// a mobile unit in the grid by mistake blocks nothing
	g.Add(*s, 7, LAND, 3000, 3000);
	KT1_CHECK(!StructureAt(*s, g, p, 3000, 3000, 7, 7, 1, scratch));
}

KT1_CASE("ORD-TRK-BOXED", "boxed in when every direction is off the map, built over or refused by the ground") {
	auto s = NewState();
	Ground g;
	const ProbeParams p = Probes();
	std::vector<UnitId> scratch;
	KT1_CHECK(!BoxedIn(*s, g, p, 1, LAND, 1000, 1000, scratch));
	KT1_CHECK_EQ(g.asked, 1);   // the first open direction ends the walk
	g.open = false;
	KT1_CHECK(BoxedIn(*s, g, p, 1, LAND, 1000, 1000, scratch));
	KT1_CHECK_EQ(g.asked, 9);
	g.open = true;
	g.asked = 0;
	Ring(*s, g);
	KT1_CHECK(BoxedIn(*s, g, p, 1, LAND, 1000, 1000, scratch));
	KT1_CHECK_EQ(g.asked, 0);   // a built-over direction never asks the ground
	s->structures.Remove(10);
	KT1_CHECK(!BoxedIn(*s, g, p, 1, LAND, 1000, 1000, scratch));
	// at the map's corner the outer directions are closed without a question
	g.asked = 0;
	g.open = false;
	KT1_CHECK(BoxedIn(*s, g, p, 1, LAND, 4, 4, scratch));
	KT1_CHECK_EQ(g.asked, 3);
	KT1_CHECK(!BoxedIn(*s, g, p, 1, 99, 4, 4, scratch));
}
