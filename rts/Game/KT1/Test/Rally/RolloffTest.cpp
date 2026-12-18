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
const std::vector<ExitPoint> LAND = {{-3, 4}, {3, 4}};
}

KT1_CASE("ROLLOFF-AIR-NO-SIDE", "#5: an aircraft gets no R3d side point at any facing, near rally or far; its exit is the T36 launch leg") {
	const RallyOrder rallies[2] = {At(1000, 1150), At(1000, 4000)};   // near (inside LAUNCH_NEAR) and far
	for (int32_t facing = 0; facing < 4; ++facing) {
		for (const RallyOrder& r: rallies) {
			ExitCorrection air;
			air.fly = true;
			Num x = -1, z = -1;
			KT1_CHECK(!SidePoint(1000, 1000, facing, LAND, r, air, x, z));
			KT1_CHECK_EQ(x, static_cast<Num>(-1));
			ExitCorrection ground;   // control: the same pad, facing and rally still give a land unit its side point
			KT1_CHECK(SidePoint(1000, 1000, facing, LAND, r, ground, x, z));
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
