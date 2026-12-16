/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Core/Builders UnderwaterLock: a flagged mobile factory may not build submerged (10-095).

#include "Game/KT1/Core/Builders/UnderwaterLock.h"
#include "Game/KT1/Test/KT1Test.h"

using namespace KT1::Core::Builders;

KT1_CASE("BLDR-UNDERWATER-QUEUE", "only production is refused and removed while a mobile factory is locked") {
	struct Order {
		int id, tag;
		int GetID() const { return id; }
		int GetTag() const { return tag; }
	};
	const Order q[] = {{-40, 1}, {10, 2}, {-70, 3}, {5, 4}};
	const auto tags = ProductionTags(q);
	KT1_CHECK_EQ(tags.size(), 2u);
	KT1_CHECK(tags[0] == 1 && tags[1] == 3);
	KT1_CHECK(ProductionOrder(-40, false, 0));
	KT1_CHECK(ProductionOrder(1, true, -70));
	KT1_CHECK(!ProductionOrder(10, false, -90));
	KT1_CHECK(!ProductionOrder(1, true, 10));
}

KT1_CASE("BLDR-UNDERWATER-LOCK", "flagged: Seabed/Sub locked, Land/Water not; unflagged: never; Unknown keeps the prior state") {
	KT1_CHECK(Locked(true, Layer::Seabed));
	KT1_CHECK(Locked(true, Layer::Sub));
	KT1_CHECK(!Locked(true, Layer::Land));
	KT1_CHECK(!Locked(true, Layer::Water));
	KT1_CHECK(!Locked(true, Layer::Unknown));
	KT1_CHECK(!Locked(false, Layer::Seabed));
	KT1_CHECK(!Locked(false, Layer::Sub));
	KT1_CHECK(!Locked(false, Layer::Land));
	KT1_CHECK(!Locked(false, Layer::Water));
	KT1_CHECK(!Locked(false, Layer::Unknown));
	KT1_CHECK(NextLocked(true, Layer::Unknown, true));
	KT1_CHECK(!NextLocked(true, Layer::Unknown, false));
	KT1_CHECK(!NextLocked(false, Layer::Unknown, true));
	KT1_CHECK(NextLocked(true, Layer::Seabed, false));
	KT1_CHECK(!NextLocked(true, Layer::Land, true));
}

KT1_CASE("BLDR-UNDERWATER-TRANSITION", "entering locked blocks, entering Land/Water restores, staying put and Unknown do nothing") {
	KT1_CHECK(LockTransition(true, Layer::Land, Layer::Seabed) == Transition::Block);
	KT1_CHECK(LockTransition(true, Layer::Water, Layer::Sub) == Transition::Block);
	KT1_CHECK(LockTransition(true, Layer::Seabed, Layer::Land) == Transition::Restore);
	KT1_CHECK(LockTransition(true, Layer::Sub, Layer::Water) == Transition::Restore);
	KT1_CHECK(LockTransition(true, Layer::Seabed, Layer::Sub) == Transition::None);
	KT1_CHECK(LockTransition(true, Layer::Sub, Layer::Seabed) == Transition::None);
	KT1_CHECK(LockTransition(true, Layer::Land, Layer::Water) == Transition::None);
	KT1_CHECK(LockTransition(true, Layer::Seabed, Layer::Unknown) == Transition::None);
	KT1_CHECK(LockTransition(true, Layer::Land, Layer::Unknown) == Transition::None);
	KT1_CHECK(LockTransition(false, Layer::Land, Layer::Seabed) == Transition::None);
	KT1_CHECK(LockTransition(false, Layer::Seabed, Layer::Land) == Transition::None);
	KT1_CHECK(LockTransition(true, true, Layer::Water) == Transition::Restore);
	KT1_CHECK(LockTransition(true, false, Layer::Sub) == Transition::Block);
}

KT1_CASE("BLDR-UNDERWATER-SPAWN", "no layer read yet: entering Seabed/Sub blocks, Land/Water/Unknown do nothing") {
	KT1_CHECK(LockTransition(true, Layer::Unknown, Layer::Seabed) == Transition::Block);
	KT1_CHECK(LockTransition(true, Layer::Unknown, Layer::Sub) == Transition::Block);
	KT1_CHECK(LockTransition(true, Layer::Unknown, Layer::Water) == Transition::None);
	KT1_CHECK(LockTransition(true, Layer::Unknown, Layer::Land) == Transition::None);
	KT1_CHECK(LockTransition(true, Layer::Unknown, Layer::Unknown) == Transition::None);
	KT1_CHECK(LockTransition(true, false, Layer::Seabed) == Transition::Block);
	KT1_CHECK(LockTransition(true, false, Layer::Water) == Transition::None);
}
