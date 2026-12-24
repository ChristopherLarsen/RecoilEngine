/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Core/Orders/LostContact.h, engine-free: an ordered attack goes on when the contact is lost (IN2, pr-int-08).

#include "../KT1Test.h"

#include "Game/KT1/Core/Intel/IntelMemoryCore.h"
#include "Game/KT1/Core/Orders/LostContact.h"

using namespace KT1::Core::Orders;

KT1_CASE("ORDERS-LOST-CONTACT", "a mobile unit's ordered attack follows a lost contact; a fixed unit's and its own picks do not") {
	KT1_CHECK(FollowsLostContact(true, false, false));    // CAcquireTargetTask.cpp:446-476
	KT1_CHECK(!FollowsLostContact(false, false, false));  // CAcquireTargetTask.cpp:262-266
	KT1_CHECK(!FollowsLostContact(true, true, false));    // its own attack, or an attack-move's
	KT1_CHECK(!FollowsLostContact(true, false, true));    // an aircraft's next pass at its own pick
}

KT1_CASE("ORDERS-TARGET-GONE", "with its target gone a direct-fire unit with no next order drives until a weapon reaches the last spot") {
	KT1_CHECK(DrivesOn(true, true, false, false));    // CUnitAttackTargetTask.cpp:1251-1262
	KT1_CHECK(!DrivesOn(true, true, false, true));    // in range already
	KT1_CHECK(!DrivesOn(true, true, true, false));    // a next order: CUnitAttackTargetTask.cpp:1142-1150
	KT1_CHECK(!DrivesOn(true, false, false, false));  // not DIRECTFIRE: :1152
	KT1_CHECK(!DrivesOn(false, true, false, false));  // a fixed gun
}

KT1_CASE("ORDERS-TARGET-GHOST", "an attack on a structure killed unseen goes on until the army's record of it goes") {
	KT1::Core::IntelMemory::Memory memory;
	const auto record = [&](int unit) -> const KT1::Core::IntelMemory::Record* {
		const auto* all = memory.Records(1);
		if (all == nullptr) return nullptr;
		const auto it = all->find(unit);
		return it != all->end() ? &it->second : nullptr;
	};
	KT1_CHECK(!GhostStands(record(7)));               // never seen
	memory.See(1, 7, 100.0f, 200.0f, 3);
	KT1_CHECK(!GhostStands(record(7)));               // alive
	memory.Died(1, 7, false);
	KT1_CHECK(GhostStands(record(7)));                // killed out of sight
	KT1_CHECK(GhostStands(record(7), 100.0f, 200.0f));
	KT1_CHECK(!GhostStands(record(7), 100.0f, 208.0f));   // another structure's ghost under the same id
	memory.Drop(1, 7);                                // its place is seen
	KT1_CHECK(!GhostStands(record(7), 100.0f, 200.0f));
	memory.See(1, 8, 50.0f, 60.0f, 3);
	memory.Died(1, 8, true);                          // killed in sight: nothing stays
	KT1_CHECK(!GhostStands(record(8)));
	KT1_CHECK(GhostOf(OnGhost(0)) == 0 && GhostOf(0) == -1 && GhostOf(DRIVES_ON) == -1);
}
