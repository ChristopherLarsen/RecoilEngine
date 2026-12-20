/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Core/Orders/GroundTries.h, engine-free: a ground attack gives way after 3 shots (PARITY:MOVE-ATK-1).

#include "../KT1Test.h"

#include "Game/KT1/Core/Orders/GroundTries.h"

using namespace KT1::Core::Orders;

KT1_CASE("ORDERS-GROUND-TRIES", "after 3 shots at a point a queued order takes over; with none queued it fires on") {
	int shots = 0; float x = 0, z = 0;
	CountGroundShot(shots, x, z, true, 100, 200);
	CountGroundShot(shots, x, z, true, 100, 200);
	KT1_CHECK(shots == 2 && !GroundAttackGivesWay(GroundShotsAt(shots, x, z, 100, 200), GROUND_TRIES, true));
	CountGroundShot(shots, x, z, true, 100, 200);
	KT1_CHECK(GroundAttackGivesWay(GroundShotsAt(shots, x, z, 100, 200), GROUND_TRIES, true));
	KT1_CHECK(!GroundAttackGivesWay(GroundShotsAt(shots, x, z, 100, 200), GROUND_TRIES, false));   // nothing queued
	KT1_CHECK(GroundShotsAt(shots, x, z, 300, 200) == 0);                                          // another point
	CountGroundShot(shots, x, z, true, 300, 200);
	KT1_CHECK(shots == 1 && x == 300);                                                             // starts again
	CountGroundShot(shots, x, z, false, 0, 0);
	KT1_CHECK(shots == 0);                                                                         // a unit target
}
