/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Core/Common Reach, engine-free. The rule (audit-engineer-assist, PARITY:faf-re CUnitRepairTask, rows "reach
// formula" and "leash while working"): gap = planar distance - larger builder footprint side - larger target skirt side;
// work starts while gap <= build distance and goes on while gap <= 2 x build distance.

#include "../KT1Test.h"

#include "Game/KT1/Core/Common/Reach.h"

using namespace KT1::Core;

namespace {
constexpr float BUILD = 40.0f;      // PARITY:faf-re UEL0105 MaxBuildDistance 5 map units, in elmos
}

KT1_CASE("COMMON-REACH-START", "a builder reaches a 5x5 factory at distance = build distance + both sides, not beyond") {
	const float builder = Reach::Side(1, 1);              // an engineer, 8 elmos
	const float factory = Reach::Side(5, 4);              // the larger side counts: 40 elmos
	KT1_CHECK_EQ(builder, 8.0f);
	KT1_CHECK_EQ(factory, 40.0f);
	const float edge = BUILD + builder + factory;         // 88
	KT1_CHECK(Reach::Starts(Reach::Gap(edge, 0, builder, factory), BUILD));
	KT1_CHECK(!Reach::Starts(Reach::Gap(edge + 0.1f, 0, builder, factory), BUILD));
	// planar: the same distance on a diagonal (3-4-5 triangle scaled)
	KT1_CHECK(Reach::Starts(Reach::Gap(48, 64, 0, 40), BUILD));     // d = 80, gap 40
	KT1_CHECK(!Reach::Starts(Reach::Gap(48, 65, 0, 40), BUILD));
	// the old centre rule (d <= build distance + radius) refused what the original allows
	KT1_CHECK(Reach::Starts(Reach::Gap(80, 0, builder, factory), BUILD));
}

// PARITY:faf-re CUnitRepairTask.cpp BuildRangeGap reads mFootprint of the builder and the skirt of the target, at least its footprint
// (RUnitBlueprint.cpp:641)
KT1_CASE("COMMON-REACH-BODY", "a mobile unit counts the original's footprint, a structure its stored size") {
	KT1_CHECK_EQ(Reach::BodySide(2, 2, true, false, 1, 1), 8.0f);       // an engineer: footprint 1, stored as 2
	KT1_CHECK_EQ(Reach::BodySide(2, 2, true, false, 0, 0), 8.0f);       // none named: half
	KT1_CHECK_EQ(Reach::BodySide(2, 2, true, false, 2, 2), 16.0f);      // footprint 2 is stored as 2 as well
	KT1_CHECK_EQ(Reach::BodySide(6, 6, true, false, 5, 5), 40.0f);
	KT1_CHECK_EQ(Reach::BodySide(6, 22, true, false, 6, 22), 176.0f);   // the larger side
	KT1_CHECK_EQ(Reach::BodySide(3, 3, true, true, 0, 0), 24.0f);       // its def counts squares itself
	KT1_CHECK_EQ(Reach::BodySide(8, 8, false, true, 0, 0), 64.0f);
	KT1_CHECK_EQ(Reach::BodySide(10, 6, false, false, 0, 0), 80.0f);    // a structure stays
	// an engineer mending a tank: 5 map units and one of each body
	KT1_CHECK_EQ(BUILD + 2 * Reach::BodySide(2, 2, true, false, 1, 1), 56.0f);
}

KT1_CASE("COMMON-REACH-CELLS", "where it stands a builder takes the original's cells: an engineer one, a commander and a deputy two") {
	KT1_CHECK_EQ(Reach::Cells(2, 1, 5.6f), 1);    // PARITY: UEL0105_unit.bp:195-197, 0.7 x 0.9
	KT1_CHECK_EQ(Reach::Cells(2, 1, 7.2f), 1);
	KT1_CHECK_EQ(Reach::Cells(2, 1, 8.8f), 2);    // PARITY: UEL0301_unit.bp, 1.1 x 1.1
	KT1_CHECK_EQ(Reach::Cells(2, 0, 8.0f), 2);    // PARITY: UEL0001_unit.bp, 1.2 x 1.2: its def names no squares
	KT1_CHECK_EQ(Reach::Cells(6, 5, 41.6f), 6);   // PARITY: UEL0401_unit.bp, 5.2 wide
	KT1_CHECK_EQ(Reach::Cells(2, 1, 0.0f), 1);    // no body named
}

KT1_CASE("COMMON-REACH-LEASH", "work under way goes on up to 2 x build distance; a new start does not") {
	const float builder = Reach::Side(1, 1);
	const float factory = Reach::Side(5, 5);
	const float at19 = Reach::Gap(48 + BUILD * 1.9f, 0, builder, factory);   // pushed to 1.9 x
	const float at21 = Reach::Gap(48 + BUILD * 2.1f, 0, builder, factory);   // pushed to 2.1 x
	KT1_CHECK(Reach::Keeps(at19, BUILD));
	KT1_CHECK(!Reach::Keeps(at21, BUILD));
	KT1_CHECK(!Reach::Starts(at19, BUILD));
	KT1_CHECK(Reach::InReach(at19, BUILD, true));
	KT1_CHECK(!Reach::InReach(at19, BUILD, false));
	KT1_CHECK(!Reach::InReach(at21, BUILD, true));
	KT1_CHECK(Reach::Keeps(Reach::Gap(48 + BUILD * 2, 0, builder, factory), BUILD));   // exactly 2 x holds
	KT1_CHECK_EQ(Reach::Side(-1, 0), 0.0f);                                          // no footprint: no side
}

// The expected values are new (2026-12-22): the case used to measure to the nearest point of the footprint (48 elmos for this
// site). The original takes the whole larger skirt side and the builder's own side: CUnitMobileBuildTask.cpp:475-488
KT1_CASE("BLD-FOOTPRINT-REACH", "BLD-005: a builder already in reach of a site is not pulled onto it, however small the model") {
	constexpr float reach = 32;
	const float builder = Reach::Side(1, 1), site = Reach::Side(4, 4);   // 8 and 32 elmos: the edge is at 72
	const float r = Reach::Radius(reach, builder, site, 0, false);
	KT1_CHECK_EQ(reach + r, 72.0f);
	KT1_CHECK_EQ(reach + Reach::Radius(reach, builder, Reach::Side(4, 2), 0, false), 72.0f);   // the larger side
	KT1_CHECK_EQ(reach + Reach::Radius(reach, builder, site, 0, true), 104.0f);                // work goes on up to twice the distance
	KT1_CHECK_EQ(reach + Reach::Radius(reach, builder, site, 54, false), 90.0f);               // 72 across, 54 up: still in reach
}

// PARITY:faf-re RUnitBlueprint.cpp:481 (MaxBuildDistance 5 by default; the pods' Economy.BuildRadius is no field), CUnitRepairTask.cpp:436-449
KT1_CASE("BLD-POD-REACH", "BP3a: an engineer drone reaches as an engineer does, whatever its height") {
	const float pod = Reach::BodySide(2, 2, true, false, 0, 0);
	const float factory = Reach::Side(5, 5);
	KT1_CHECK_EQ(BUILD + Reach::Radius(BUILD, pod, factory, 0, false), 88.0f);
	const float up = BUILD + Reach::Radius(BUILD, pod, factory, 24, false);   // 3 map units up: 88 across is still the edge
	KT1_CHECK(std::fabs(up * up - (88.0f * 88.0f + 24.0f * 24.0f)) < 0.1f);
}

// PARITY:faf-re CUnitReclaimTask.cpp:502-505, 523, 600: the build distance between the two footprints, no twice of it while it works
KT1_CASE("BLD-RECLAIM-REACH", "a reclaim reaches the build distance from footprint to footprint") {
	const float engineer = Reach::BodySide(2, 2, true, false, 1, 1);
	const float wreck = Reach::BodySide(2, 2, true, false, 1, 1);
	KT1_CHECK_EQ(BUILD + Reach::RadiusFor(BUILD, BUILD, engineer, wreck, 0), 56.0f);           // 5 + 1 + 1 map units
	KT1_CHECK_EQ(BUILD + Reach::RadiusFor(BUILD, BUILD, engineer, Reach::Side(5, 5), 0), 88.0f);
}

// PARITY:faf-re CUnitCaptureTask.cpp:128-139, 316, 342: fixed distances, whatever the builder's build distance
KT1_CASE("BLD-CAPTURE-REACH", "a capture starts at 5 map units and holds to 10, for a commander's long reach as for an engineer's") {
	const float side = Reach::Side(1, 1);
	for (const float build: {40.0f, 80.0f}) {
		KT1_CHECK_EQ(build + Reach::RadiusFor(Reach::CaptureLimit(false), build, side, side, 0), 56.0f);
		KT1_CHECK_EQ(build + Reach::RadiusFor(Reach::CaptureLimit(true), build, side, side, 0), 96.0f);
	}
}

// PARITY:faf-re CUnitReclaimTask.cpp:523-535, 552-557, 600, 688
KT1_CASE("BLD-RECLAIM-PATROL", "a patrol whose walk ends short of a wreck reclaims it from within its guard scan radius") {
	constexpr float SCAN = 208.0f;      // PARITY:fa-lua blueprints-units.lua: builders 26 map units
	KT1_CHECK_EQ(Reach::ReclaimLimit(BUILD, SCAN, true, true, true), SCAN);
	KT1_CHECK_EQ(Reach::ReclaimLimit(BUILD, SCAN, true, true, false), BUILD);    // it walks up first
	KT1_CHECK_EQ(Reach::ReclaimLimit(BUILD, SCAN, true, false, true), BUILD);    // a player's order
	KT1_CHECK_EQ(Reach::ReclaimLimit(BUILD, SCAN, false, true, true), BUILD);    // a unit
	KT1_CHECK_EQ(Reach::ReclaimLimit(BUILD, 0, true, true, true), BUILD);
}

KT1_CASE("COMMON-REACH-BODIES", "a helper or donor reaches a big body from farther than build distance plus one side") {
	KT1_CHECK(Reach::Reaches(88, 0, 8, 40, BUILD) && !Reach::Reaches(88.1f, 0, 8, 40, BUILD));
	KT1_CHECK(Reach::Reaches(48 + 1, 64, 8, 40, BUILD));   // centres 81 apart: past build distance + the target's 40
	KT1_CHECK(!Reach::Reaches(100, 0, 8, 16, BUILD) && Reach::Helps(100, 0, 8, 16, BUILD, 60));   // where its guard stops
	KT1_CHECK(Reach::Helps(64, 0, 8, 16, BUILD, 0) && !Reach::Helps(100.1f, 0, 8, 16, BUILD, 60));
}
