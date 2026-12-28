/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Rally core cases of the factory roll-off: FactoryUnit.lua CalculateRollOffPoint through the exit points, and
// SeaFactoryUnit.lua's naval correction. Each expected value is worked by hand from the Lua named in the case text.

#include <vector>

#include "Game/KT1/Core/Rally/RallyCore.h"
#include "Game/KT1/Test/KT1Test.h"

using namespace KT1::Core::Rally;

namespace {

RallyOrder At(Num x, Num z) {
	RallyOrder o;
	o.kind = Kind::Move;
	o.point = true;
	o.x = x;
	o.z = z;
	return o;
}

const std::vector<ExitPoint> NAVAL = {{static_cast<Num>(-2.5), -8}, {static_cast<Num>(-2.5), 8}};

} // namespace

KT1_CASE("ROLLOFF-NAVAL", "SeaFactoryUnit.lua CalculateRollOffPoint: the point's side becomes the build point's lateral and its forward grows by 1.01 + 0.105 * SizeZ") {
	// south-facing factory at (1000, 1000): (980, 936) and (980, 1064); a rally at (1000, -3000) takes the first either way.
	// Corrected (lateral 0.4, SizeZ 6 -> 1.64) it is (1000 + 0.4 * 8, 1000 - 8 * 1.64 * 8) = (1003.2, 895.04)
	ExitCorrection c;
	c.naval = true;
	c.lateral = static_cast<Num>(0.4);
	c.sizeZ = 6;
	Num x = 0, z = 0;
	KT1_CHECK(SidePoint(1000, 1000, 0, NAVAL, At(1000, -3000), c, x, z));
	KT1_CHECK_EQ(x, static_cast<Num>(1003.2));
	KT1_CHECK_EQ(z, static_cast<Num>(895.04));
}

KT1_CASE("ROLLOFF-PLAIN", "FactoryUnit.lua CalculateRollOffPoint: without the naval correction the base side point is picked") {
	// the same facts with the correction off: (980, 936)
	Num x = 0, z = 0;
	KT1_CHECK(SidePoint(1000, 1000, 0, NAVAL, At(1000, -3000), x, z));
	KT1_CHECK_EQ(x, static_cast<Num>(980));
	KT1_CHECK_EQ(z, static_cast<Num>(936));
}

KT1_CASE("ROLLOFF-CLEAR", "a long hull goes ahead until its stern is past the dock, either way out; a short one keeps the original's point") {
	ExitCorrection c;
	c.naval = true;
	c.sizeZ = 6;
	c.clear = 16;   // over 8 * 1.64 = 13.12
	Num x = 0, z = 0;
	KT1_CHECK(SidePoint(1000, 1000, 0, NAVAL, At(1000, 3000), c, x, z));
	KT1_CHECK_EQ(z, static_cast<Num>(1128));
	KT1_CHECK(SidePoint(1000, 1000, 0, NAVAL, At(1000, -3000), c, x, z));
	KT1_CHECK_EQ(z, static_cast<Num>(872));
	c.clear = 10;
	KT1_CHECK(SidePoint(1000, 1000, 0, NAVAL, At(1000, -3000), c, x, z));
	KT1_CHECK_EQ(z, static_cast<Num>(895.04));
}

KT1_CASE("ROLLOFF-SIZE", "SeaFactoryUnit.lua CalculateRollOffPoint: SizeZ 3 grows the forward by 1.325; lateral 0 lies on the build point's axis") {
	// a rally at (1000, 3000) takes the point 8 ahead: (980, 1064) uncorrected; corrected (lateral 0, SizeZ 3 -> 1.325) it is
	// (1000 + 0 * 8, 1000 + 8 * 1.325 * 8) = (1000, 1084.8)
	ExitCorrection c;
	c.naval = true;
	c.lateral = 0;
	c.sizeZ = 3;
	Num x = 0, z = 0;
	KT1_CHECK(SidePoint(1000, 1000, 0, NAVAL, At(1000, 3000), c, x, z));
	KT1_CHECK_EQ(x, static_cast<Num>(1000));
	KT1_CHECK_EQ(z, static_cast<Num>(1084.8));
}

namespace {

const std::vector<ExitPoint> LAND = {{3, 0}, {-3, 0}};
const std::vector<Num> LAND_SPINS = {90, -90};
const std::vector<ExitPoint> AIR = {{0, 3}, {-3, 0}};
const std::vector<Num> AIR_SPINS = {0, -90};

BuildSpinFacts Spun(const std::vector<ExitPoint>& points, const std::vector<Num>& spins, int32_t facing) {
	BuildSpinFacts f;
	f.fx = 1000; f.fz = 1000;
	f.facing = facing;
	f.points = points;
	f.spins = spins;
	return f;
}

} // namespace

KT1_CASE("ROLLOFF-SPIN", "DS-000171: FactoryUnit.lua CalculateRollOffPoint: a product is built turned by the exit point nearest the rally") {
	const RallyOrder east = At(3000, 1000), west = At(-1000, 1000);
	BuildSpinFacts f = Spun(LAND, LAND_SPINS, 0);
	KT1_CHECK_EQ(BuildSpin(f), static_cast<Num>(90));      // the default rally ahead: a tie keeps the first
	f.first = &east;
	KT1_CHECK_EQ(BuildSpin(f), static_cast<Num>(90));
	f.first = &west;
	KT1_CHECK_EQ(BuildSpin(f), static_cast<Num>(-90));
	// owner 2026-12-26 (playtest bug 32): units leave by the building's ramps, which turn with it. Facing north the west side is
	// the first point's, a quarter turn from the front (north) to the west; before, the product stood with its back to its exit
	f.facing = 2;
	KT1_CHECK_EQ(BuildSpin(f), static_cast<Num>(90));
	f.first = &east;
	KT1_CHECK_EQ(BuildSpin(f), static_cast<Num>(-90));
	f.first = nullptr;                                     // the default rally ahead: a tie takes the east side, as facing south
	KT1_CHECK_EQ(BuildSpin(f), static_cast<Num>(-90));
	BuildSpinFacts a = Spun(AIR, AIR_SPINS, 0);
	KT1_CHECK_EQ(BuildSpin(a), static_cast<Num>(0));       // the default rally ahead takes the point ahead
	a.first = &west;
	KT1_CHECK_EQ(BuildSpin(a), static_cast<Num>(-90));
	a.facing = 2;                                          // turned with the factory: (1000, 976) and (1024, 1000)
	KT1_CHECK_EQ(BuildSpin(a), static_cast<Num>(0));
	a.first = &east;
	KT1_CHECK_EQ(BuildSpin(a), static_cast<Num>(-90));
}

KT1_CASE("ROLLOFF-WINGED", "a plane faces the default rally on a side-exit pad without overriding an order or a forced turn") {
	const std::vector<ExitPoint> points = {{2.75f, 0.35f}, {-2.75f, 0.35f}};
	const RallyOrder east = At(3000, 1000), west = At(-1000, 1000);
	const Num forced = -90;
	for (int facing = 0; facing < 4; ++facing) {
		BuildSpinFacts f = Spun(points, LAND_SPINS, facing);
		// FAC-002 R8a: a non-winged tie keeps the first exit except when
		// facing north (2), where the last exit keeps it on the east side.
		KT1_CHECK_EQ(BuildSpin(f), static_cast<Num>(facing == 2 ? -90 : 90));
		f.winged = true;
		KT1_CHECK_EQ(BuildSpin(f), static_cast<Num>(0));   // relative to the factory
		f.own = &forced;
		KT1_CHECK_EQ(BuildSpin(f), forced);
	}
	BuildSpinFacts f = Spun(points, LAND_SPINS, 0);
	f.winged = true;
	f.first = &east;
	KT1_CHECK_EQ(BuildSpin(f), static_cast<Num>(90));
	f.first = &west;
	KT1_CHECK_EQ(BuildSpin(f), static_cast<Num>(-90));
}

KT1_CASE("ROLLOFF-SPIN-OWN", "DS-000171: a product's own turn (ForcedBuildSpin) wins, 0 too; without exit points or data nothing turns") {
	const Num side = 90, none = 0;
	BuildSpinFacts f = Spun(AIR, AIR_SPINS, 0);
	f.own = &side;
	KT1_CHECK_EQ(BuildSpin(f), static_cast<Num>(90));
	const RallyOrder west = At(-1000, 1000);
	f.first = &west;
	f.own = &none;
	KT1_CHECK_EQ(BuildSpin(f), static_cast<Num>(0));
	f.own = nullptr;
	f.spins = {};
	KT1_CHECK_EQ(BuildSpin(f), static_cast<Num>(0));       // a point without a turn
	f.own = &side;
	f.points = {};
	KT1_CHECK_EQ(BuildSpin(f), static_cast<Num>(0));       // no exit points
	RallyOrder guard;
	guard.kind = Kind::Guard;
	guard.point = false;
	BuildSpinFacts g = Spun(LAND, LAND_SPINS, 0);
	g.first = &guard;
	KT1_CHECK_EQ(BuildSpin(g), static_cast<Num>(0));       // a rally on a unit picks no exit point
}

namespace {
const std::vector<ExitPoint> PAD = {{-3, 4}, {3, 4}};
const std::vector<ExitPoint> RAMPS = {{0, 3}, {0, -3}};   // a factory with its ramps at the front and the back
}

KT1_CASE("ROLLOFF-WAY", "playtest bug 32: a unit on the platform steers straight over the edge of the ramp nearest its goal, at every facing") {
	// a 5 x 5 building: its edge 20 elmos from the centre, the unit steered 16 past it
	std::vector<WayOut> ways;
	WaysOut(RAMPS, 0, 20, 20, 500, 90, ways);              // a goal to the east, a little south: the front (south) ramp, not the wall
	KT1_CHECK_EQ(ways.size(), size_t(2));
	KT1_CHECK(ways[0].x == 0 && ways[0].z == 36 && ways[0].dirX == 0 && ways[0].dirZ == 1 && !ways[0].straight);
	KT1_CHECK(ways[1].z == -36 && ways[1].dirZ == -1);     // the other one, if a building stands at the first
	WaysOut(RAMPS, 1, 20, 20, 500, 90, ways);              // facing east: the front ramp is the east one
	KT1_CHECK(ways[0].x == 36 && ways[0].z == 0 && ways[0].dirX == 1);
	WaysOut(RAMPS, 0, 20, 20, 2, -200, ways);              // right in front of the back ramp: straight there
	KT1_CHECK(ways[0].straight && ways[0].dirZ == -1);
	WaysOut(LAND, 0, 20, 20, -90, 500, ways);              // side ramps
	KT1_CHECK(ways[0].x == -36 && ways[0].z == 0 && !ways[0].straight);
	WaysOut(LAND, 1, 20, 20, -90, 500, ways);              // facing east its side ramps lie north and south
	KT1_CHECK(ways[0].x == 0 && ways[0].z == 36);
	WaysOut(LAND, 2, 20, 20, 0, -40, ways);                // facing north, as near to both: by the east side (FAC-002 R8a (b), measured)
	KT1_CHECK(ways[0].dirX == 1 && ways[1].dirX == -1);
	WaysOut({}, 0, 20, 20, 5, 5, ways);
	KT1_CHECK(ways.empty());
}

KT1_CASE("ROLLOFF-AIR-NO-SIDE", "#5: an aircraft gets no R3d side point at any facing, near rally or far; its exit is the T36 launch leg") {
	const RallyOrder rallies[2] = {At(1000, 1150), At(1000, 4000)};   // near (inside LAUNCH_NEAR) and far
	for (int32_t facing = 0; facing < 4; ++facing) {
		for (const RallyOrder& r: rallies) {
			ExitCorrection air;
			air.fly = true;
			Num x = -1, z = -1;
			KT1_CHECK(!SidePoint(1000, 1000, facing, PAD, r, air, x, z));
			KT1_CHECK_EQ(x, static_cast<Num>(-1));
			ExitCorrection ground;   // control: the same pad, facing and rally still give a land unit its side point
			KT1_CHECK(SidePoint(1000, 1000, facing, PAD, r, ground, x, z));
		}
	}
}

KT1_CASE("ROLLOFF-AIR-NAVAL-FAC", "#5: an aircraft from a naval factory (naval correction off, fly on) also gets no side point") {
	ExitCorrection c;
	c.fly = true;
	c.sizeZ = 6;
	Num x = 0, z = 0;
	KT1_CHECK(!SidePoint(1000, 1000, 0, NAVAL, At(1000, -3000), c, x, z));
}

KT1_CASE("RALLY-AI-DRIVE", "AI-020-C: only an AI builder skips the drive out of its factory") {
	KT1_CHECK(SkipsDrive(true, true));
	KT1_CHECK(!SkipsDrive(true, false));
	KT1_CHECK(!SkipsDrive(false, true));
	KT1_CHECK(!SkipsDrive(false, false));
}

KT1_CASE("LAUNCH-CLEAR", "L24584: a new plane is off its factory once all of it is past the footprint, over any edge; the footprint's own sides count") {
	// a footprint of 48 x 80 elmos (half sides 24 and 40), an aircraft 16 long: clear from 24 + 8 = 32 aside, 40 + 8 = 48 ahead
	KT1_CHECK(OverFactory(0, 0, 24, 40, 8));
	KT1_CHECK(OverFactory(0, 47, 24, 40, 8) && !OverFactory(0, 48, 24, 40, 8));
	KT1_CHECK(OverFactory(0, -47, 24, 40, 8) && !OverFactory(0, -48, 24, 40, 8));
	KT1_CHECK(OverFactory(31, 0, 24, 40, 8) && !OverFactory(32, 0, 24, 40, 8));
	KT1_CHECK(OverFactory(-31, 0, 24, 40, 8) && !OverFactory(-32, 0, 24, 40, 8));
	KT1_CHECK(!OverFactory(0, 40, 40, 24, 8));   // turned a quarter
}
