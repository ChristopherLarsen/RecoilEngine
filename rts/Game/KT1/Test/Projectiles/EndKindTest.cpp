/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Core tests: how a shot ended, for its effect layers (air-end-1221).

#include "Game/KT1/Core/Projectiles/EndKind.h"
#include "Game/KT1/Test/KT1Test.h"

using namespace KT1::Core::Projectiles;

namespace {
int Count(const EndKind& k) { return k.airOpen + k.landOpen + k.unitGround + k.unitAir + k.feature + k.shot; }
} // namespace

KT1_CASE("END-KIND-AIR", "a shot that runs out over the ground ends in the air at any height; one that meets the ground does not") {
	for (const float altitude : {AIR_END_ALTITUDE, 10.0f, 19.0f, 20.0f, 500.0f}) {
		const EndKind k = EndKindOf(Struck::Nothing, altitude, true, false);
		KT1_CHECK(k.airOpen && Count(k) == 1);
	}
	for (const float altitude : {-5.0f, 0.0f, 1.0f}) {
		const EndKind k = EndKindOf(Struck::Nothing, altitude, true, false);
		KT1_CHECK(k.landOpen && Count(k) == 1);
	}
}

KT1_CASE("END-KIND-UNIT", "a unit in the air, one on the ground and a wreck are told apart at any height") {
	for (const float altitude : {0.0f, 100.0f}) {
		const EndKind ground = EndKindOf(Struck::GroundUnit, altitude, true, false);
		KT1_CHECK(ground.unitGround && Count(ground) == 1);
		const EndKind air = EndKindOf(Struck::AirUnit, altitude, true, false);
		KT1_CHECK(air.unitAir && Count(air) == 1);
		const EndKind wreck = EndKindOf(Struck::Feature, altitude, true, false);
		KT1_CHECK(wreck.feature && Count(wreck) == 1);
	}
	KT1_CHECK(EndKindOf(Struck::GroundUnit, 30.0f, false, false).unitGround);   // a ship at the waterline
}

KT1_CASE("END-KIND-WATER", "on and under the water only the water's own kinds show, but for a ship and a met shot") {
	for (const bool under : {false, true})
		KT1_CHECK(Count(EndKindOf(Struck::Nothing, 50.0f, false, under)) == 0);
	for (const Struck struck : {Struck::GroundUnit, Struck::AirUnit, Struck::Feature})
		KT1_CHECK(Count(EndKindOf(struck, 50.0f, false, true)) == 0);
}

KT1_CASE("END-KIND-SHOT", "an interceptor that meets its shot is no air end, above and under the water; a shield hit is none of these") {
	for (const bool under : {false, true}) {
		const EndKind k = EndKindOf(Struck::Shot, 200.0f, !under, under);
		KT1_CHECK(k.shot && Count(k) == 1);
	}
	KT1_CHECK(Count(EndKindOf(Struck::Shield, 200.0f, true, false)) == 0);
}
