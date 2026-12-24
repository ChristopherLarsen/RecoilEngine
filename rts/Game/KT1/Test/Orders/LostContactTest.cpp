/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Core/Orders/LostContact.h, engine-free: an ordered attack goes on when the contact is lost (IN2, pr-int-08).

#include "../KT1Test.h"

#include "Game/KT1/Core/Intel/IntelMemoryCore.h"
#include "Game/KT1/Core/Orders/LostContact.h"

using namespace KT1::Core::Orders;

KT1_CASE("ORDERS-LOST-CONTACT", "a mobile unit's attack follows a lost contact, its own on an attack-move, patrol or guard too; an idle unit's does not") {
	KT1_CHECK(FollowsLostContact(true, false, false, false));    // CAcquireTargetTask.cpp:446-476
	KT1_CHECK(FollowsLostContact(true, true, false, false));     // an aircraft's ordered attack
	KT1_CHECK(!FollowsLostContact(false, false, false, false));  // CAcquireTargetTask.cpp:262-266
	KT1_CHECK(FollowsLostContact(true, false, true, true));      // CUnitPatrolTask.cpp:853-864, CUnitGuardTask.cpp:1581-1589
	KT1_CHECK(!FollowsLostContact(true, false, true, false));    // an idle unit's own
	KT1_CHECK(!FollowsLostContact(true, true, true, true));      // an aircraft's own
	KT1_CHECK(!FollowsLostContact(false, false, true, true));    // a fixed gun's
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
	KT1_CHECK(GhostStands(record(7), 3, 100.0f, 200.0f));
	memory.Drop(1, 7);                                // its place is seen
	KT1_CHECK(!GhostStands(record(7), 100.0f, 200.0f));
	memory.See(1, 8, 50.0f, 60.0f, 3);
	memory.Died(1, 8, true);                          // killed in sight: nothing stays
	KT1_CHECK(!GhostStands(record(8)));
	KT1_CHECK(GhostOf(OnGhost(0)) == 0 && GhostOf(0) == -1 && GhostOf(DRIVES_ON) == -1);
}

KT1_CASE("ORDERS-GHOST-REUSED-ID", "a unit under the id of a dead structure dies: the attack on it does not go on at the old structure's place") {
	KT1::Core::IntelMemory::Memory memory;
	memory.See(1, 7, 100.0f, 200.0f, 3);
	memory.Died(1, 7, false);
	const auto& record = memory.Records(1)->at(7);
	memory.Died(1, 7, false);                         // the next unit with this id, a tank or a structure never seen: the record stays
	KT1_CHECK(record.dead && record.x == 100.0f);
	KT1_CHECK(!GhostStands(&record, 9, 640.0f, 80.0f));
	KT1_CHECK(!GhostStands(&record, 9, 100.0f, 200.0f));  // another kind on the same spot
	KT1_CHECK(!GhostStands(&record, 3, 640.0f, 80.0f));   // the same kind elsewhere
}

KT1_CASE("ORDERS-OWN-PICK", "a target a unit took by itself stays its own until its attack on it ends, whatever order ends ahead of it") {
	constexpr int T = 40;
	constexpr unsigned PICK = 7, SPECIAL = 9, PLAYER = 11;
	KT1_CHECK(TookItself(T, PICK, T, PICK, false));
	KT1_CHECK(!PickEnds(SPECIAL, PICK, false));       // the commander's special shot, put in ahead of it, is over
	KT1_CHECK(PickEnds(PICK, PICK, false));
	KT1_CHECK(!TookItself(T, PLAYER, T, PICK, false));    // the player's order on the same target is the player's
	KT1_CHECK(!TookItself(41, PICK, T, PICK, false) && !TookItself(-1, 0, -1, 0, false));
	KT1_CHECK(TookItself(T, PLAYER, T, PICK, true) && !PickEnds(PICK, PICK, true));   // an aircraft's next pass is a new order
}

KT1_CASE("ORDERS-FALSE-LOST", "a unit's own attack on a false contact lasts while the jammer is found, radar over the contact's place or not; then it ends as an order does") {
	KT1_CHECK(FollowsFalse(true, true, false, true) && FollowsFalse(true, true, false, false));
	KT1_CHECK(FollowsFalse(true, false, false, false));   // a fixed unit's order
	KT1_CHECK(!FollowsFalse(true, false, false, true));   // but not its own gun's pick
	KT1_CHECK(!FollowsFalse(true, true, true, true));     // an aircraft's own
	KT1_CHECK(!FollowsFalse(false, true, false, true) && !FollowsFalse(false, true, false, false));   // no army finds the jammer
	KT1_CHECK(MayDriveOn(false, false) && MayDriveOn(true, true));
	KT1_CHECK(!MayDriveOn(true, false));                  // its own target, killed
}
