/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 UnitScript: wheels on hovering and walking units, wheel numbers with a gap, and the landing gear's legs (MovingParts.h).

#include <cmath>
#include <map>

#include "Game/KT1/Core/UnitAnim/Transform.h"
#include "Game/KT1/Core/UnitScript/MovingParts.h"
#include "Game/KT1/Test/KT1Test.h"

namespace {
using namespace KT1::Core::UnitAnim;
namespace US = KT1::Core::UnitScript;
bool Near(float a, float b) { return std::fabs(a - b) < 1e-4f; }
}

KT1_CASE("MOVING-PARTS-WHEELS", "a hovering or walking unit's wheels roll forward with the way over the ground, and stand on water and while held") {
	for (const int loco : {L_HOVER, L_LEGS}) {
		UnitState u;
		u.loco = loco; u.wr = 2; u.land = true; u.vs = 10;
		KT1_CHECK(Near(US::WheelRate(u, 1, 3, false), 5) && Near(US::WheelRate(u, -1, 3, false), 5));
		u.vs = -10;
		KT1_CHECK(Near(US::WheelRate(u, 1, 3, false), -5));
		u.vs = 0; u.turn = 1;   // on the spot: each side its own way
		KT1_CHECK(Near(US::WheelRate(u, 1, 3, false), -1.5f) && Near(US::WheelRate(u, -1, 3, false), 1.5f));
		KT1_CHECK(US::WheelRate(u, 1, 3, true) == 0);
		u.land = false; u.vs = 10;
		KT1_CHECK(US::WheelRate(u, 1, 3, false) == 0);
	}
}

KT1_CASE("MOVING-PARTS-WHEEL-CAP", "a small wheel at full speed stays under a third of a turn a pose, so it never seems to run backwards") {
	UnitState u;
	u.loco = L_TREADS; u.wr = 0.3f; u.stride = Transform::TAU * u.wr; u.sl = u.sr = 24 / u.stride;
	const float step = US::WheelRate(u, 1, 2, false) * 0.1f;
	KT1_CHECK(step > 0 && step < Transform::TAU / 3);
	u.sl = -u.sl;
	KT1_CHECK(US::WheelRate(u, 1, 2, false) < 0 && US::WheelRate(u, -1, 2, false) > 0);
}

KT1_CASE("MOVING-PARTS-NUMBERS", "every wheel is found though the model leaves numbers out") {
	const std::map<std::string, int> pieces = {{"wheel1", 1}, {"wheel2", 2}, {"wheel11", 3}, {"wheel10", 4}, {"wheel_l", 5}, {"wheels", 6}, {"base", 0}};
	KT1_CHECK((US::NumberedAll(pieces, "wheel") == std::vector<int>{1, 2, 10, 11}));
}

KT1_CASE("MOVING-PARTS-GEAR", "the gear's legs are read with axis, down and up; a broken entry is left out") {
	const auto legs = US::ReadGearLegs("gear1:x:-86:0,door_l:z:90:0,gear_nose:x:0:-86,bad:x:1,worse:x:a:b");
	KT1_CHECK(legs.size() == 3);
	KT1_CHECK(legs[0].name == "gear1" && legs[0].axis == 0 && legs[0].down == -86 && legs[0].up == 0);
	KT1_CHECK(legs[1].name == "door_l" && legs[1].axis == 2 && legs[1].down == 90);
	KT1_CHECK(legs[2].down == 0 && legs[2].up == -86);
	KT1_CHECK(US::ReadGearLegs("").empty());
}
