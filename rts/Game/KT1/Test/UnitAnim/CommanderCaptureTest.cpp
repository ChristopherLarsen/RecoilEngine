/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 released-case row without a test (UNTESTED.md): CMD-006-G2. The expected value is the released case text: while a
// capture runs (a work order, the unit standing, the script's StartBuilding set) there is no gun shot and no special shot;
// both are free again once the capture ends.

#include "Game/KT1/Core/UnitAnim/AraCommander.h"
#include "Game/KT1/Test/KT1Test.h"

namespace Ara = KT1::Core::UnitAnim::AraCommander;

KT1_CASE("CMD-006-G2", "an enemy in range while a capture runs, special shot charged: no gun shot and no special shot until the capture ends") {
	const bool working = Ara::Working(true, false, true);   // capturing: building set by StartBuilding, standing, a work command
	KT1_CHECK(working);
	Ara::GunInput gun;
	gun.working = working;
	KT1_CHECK(Ara::AimGun(gun) == Ara::GunAim::TrackWork);
	KT1_CHECK(Ara::BlockGun(gun, false, 0, 0, 8, 40));       // the gun does not fire

	Ara::Charge charge;
	Ara::ShotInput shot{ .energy = 1000, .building = true };   // charged: energy far above the threshold
	KT1_CHECK(!Ara::AimShot(charge, shot, 100, 10, 30));     // the special shot does not arm
	KT1_CHECK(Ara::BlockShot(charge, shot, 100, 10, 6));     // and does not fire

	// the capture ends: neither gate holds any more
	KT1_CHECK(!Ara::Working(false, false, false));
	gun.working = false;
	KT1_CHECK(Ara::AimGun(gun) == Ara::GunAim::Aim);
	shot.building = false;
	KT1_CHECK(Ara::AimShot(charge, shot, 100, 20, 30));
	KT1_CHECK(!Ara::BlockShot(charge, shot, 100, 26, 6));
}
