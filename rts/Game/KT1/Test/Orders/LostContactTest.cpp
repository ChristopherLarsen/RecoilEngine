/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Core/Orders/LostContact.h, engine-free: an ordered attack goes on when the contact is lost (IN2, pr-int-08).

#include "../KT1Test.h"

#include "Game/KT1/Core/Orders/LostContact.h"

using namespace KT1::Core::Orders;

KT1_CASE("ORDERS-LOST-CONTACT", "a mobile unit's ordered attack follows a lost contact; a fixed unit's and its own picks do not") {
	KT1_CHECK(FollowsLostContact(true, false, false));    // CAcquireTargetTask.cpp:446-476
	KT1_CHECK(!FollowsLostContact(false, false, false));  // CAcquireTargetTask.cpp:262-266
	KT1_CHECK(!FollowsLostContact(true, true, false));    // its own attack, or an attack-move's
	KT1_CHECK(!FollowsLostContact(true, false, true));    // an aircraft's next pass at its own pick
}
