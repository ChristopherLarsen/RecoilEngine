/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Core/Orders/GroundTries.h, engine-free: a ground attack gives way after 3 shots (PARITY:MOVE-ATK-1).

#include "../KT1Test.h"

#include "Game/KT1/Core/Orders/GroundTries.h"

using namespace KT1::Core::Orders;

KT1_CASE("ORDERS-GROUND-WAY", "an attack on a point that cannot be reached ends for the order behind it; a unit pushed out of range sets out again") {
	// driving, failed, ended at the point, fires, an order behind
	KT1_CHECK(GroundWayNext(true, false, true, false, true) == GroundWay::GoOn);
	KT1_CHECK(GroundWayNext(false, true, false, false, true) == GroundWay::End);      // no way there
	KT1_CHECK(GroundWayNext(false, false, true, false, true) == GroundWay::End);      // the way ended short of its range
	KT1_CHECK(GroundWayNext(false, false, false, false, true) == GroundWay::SetOut);  // stopped in range, then pushed out of it
	KT1_CHECK(GroundWayNext(false, false, false, false, false) == GroundWay::SetOut);
	KT1_CHECK(GroundWayNext(false, true, false, false, false) == GroundWay::GoOn);    // nothing waits: it stands with its order
	KT1_CHECK(GroundWayNext(false, true, false, true, true) == GroundWay::GoOn);      // its longer gun fires: the tries end it
}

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
