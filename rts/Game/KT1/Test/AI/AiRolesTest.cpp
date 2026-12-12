/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
#include "Game/KT1/Core/AI/AiRoles.h"
#include "Game/KT1/Test/KT1Test.h"
using namespace KT1::Core::AI::Roles;

KT1_CASE("AI-ROLE-GIANT", "14-051: carriers and mobile factories build and hold, saucers hunt structures, others assault") {
	KT1_CHECK(ActFor(Giant::Carrier) == GiantAct::BuildAndHold);
	KT1_CHECK(ActFor(Giant::MobileFactory) == GiantAct::BuildAndHold);
	KT1_CHECK(ActFor(Giant::Saucer) == GiantAct::HuntStructure);
	KT1_CHECK(ActFor(Giant::Battleship) == GiantAct::Assault);
}

KT1_CASE("AI-ROLE-PLATOON", "14-052: reclaim, capture, missile and hunt platoons pick their own targets") {
	std::vector<Thing> t(5);
	t[0] = {1, 10, 0, 5, 1, false, false, false};      // DESIGN: test scene; small wreck
	t[1] = {2, 50, 0, 80, 1, false, false, false};     // big wreck
	t[2] = {3, 30, 0, 300, 0.9f, true, true, false};   // healthy enemy structure
	t[3] = {4, 40, 0, 200, 0.3f, true, true, true};    // hurt shielded enemy structure
	t[4] = {5, 2000, 0, 900, 1, true, true, false};    // far enemy structure
	KT1_CHECK_EQ(PickTarget(Platoon::Reclaim, 0, 0, t), 2);
	KT1_CHECK_EQ(PickTarget(Platoon::Capture, 0, 0, t), 4);
	KT1_CHECK_EQ(PickTarget(Platoon::TacticalMissile, 0, 0, t), 3);
	KT1_CHECK_EQ(PickTarget(Platoon::Hunt, 0, 0, t), 5);
	KT1_CHECK_EQ(PickTarget(Platoon::Reclaim, 5000, 0, t), -1);
}
