/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 AI core cases: the AI command unit's behaviour (port 14-050).

#include "Game/KT1/Core/AI/AiCommander.h"
#include "Game/KT1/Test/KT1Test.h"

namespace {
using namespace KT1::Core::AI::Commander;

Input Base()
{
	Input in;
	in.time = 120; in.shotRange = 30; in.energy = 5000; in.shotEnergy = 2000; in.health = 1;   // DESIGN: test scene
	return in;
}
Seen Enemy(int unit, float x, Prey p) { Seen s; s.unit = unit; s.x = x; s.prey = p; return s; }
}

KT1_CASE("AI-CDR-SHOOT", "14-050: an enemy in reach of home draws the special shot at the most wanted target") {
	Input in = Base();
	in.enemies = {Enemy(5, 20, Prey::T1Mobile), Enemy(9, 35, Prey::T2Artillery), Enemy(3, 90, Prey::Giant)};
	const Decision d = Decide(in);
	KT1_CHECK(d.act == Act::Shoot);
	KT1_CHECK_EQ(d.target, 9);   // the giant is out of reach (range 30 + margin 10)
	in.energy = 100;
	KT1_CHECK(Decide(in).act == Act::Charge);
	in.time = 30;
	KT1_CHECK(Decide(in).act == Act::None);   // the opening minute
	in.time = 120; in.upgrading = true;
	KT1_CHECK(Decide(in).act == Act::None);
}

KT1_CASE("AI-CDR-REFUSE", "14-050: away from the base core it refuses a fight the enemy's strength wins, and walks home") {
	Input in = Base();
	in.shotRange = 50; in.x = 50; in.enemies = {Enemy(4, 55, Prey::T1Mobile)};
	in.enemyStrength = 100; in.ownStrength = 10; in.selfStrength = 60;
	KT1_CHECK(Decide(in).act == Act::Return);
	in.enemyStrength = 40;
	KT1_CHECK(Decide(in).act == Act::Shoot);
	in.x = 10; in.enemyStrength = 1000;   // inside the core: it just shoots
	KT1_CHECK(Decide(in).act == Act::Shoot);
}

KT1_CASE("AI-CDR-RUN", "14-050: hurt and swarmed it runs to a defence; hurt in a fight away from home it stops; strayed it returns") {
	Input in = Base();
	in.health = 0.6f; in.landNear = 4; in.hasRunSpot = true; in.runX = -50;
	KT1_CHECK(Decide(in).act == Act::Retreat);
	in.landNear = 3;
	KT1_CHECK(Decide(in).act == Act::None);
	in.giantNear = true;
	KT1_CHECK(Decide(in).act == Act::Retreat);

	Input f = Base();
	f.x = 35; f.fighting = true; f.health = 0.7f; f.enemies = {Enemy(1, 30, Prey::T1Mobile)};
	KT1_CHECK(Decide(f).act == Act::StopFight);

	Input h = Base();
	h.x = 41;
	KT1_CHECK(Decide(h).act == Act::Return);
	h.x = 39;
	KT1_CHECK(Decide(h).act == Act::None);
}

KT1_CASE("AI-CDR-PREY", "14-050: target classes in the original's order") {
	KT1_CHECK(PreyOf(true, 1, true, false) == Prey::Giant);
	KT1_CHECK(PreyOf(false, 3, true, true) < PreyOf(false, 3, true, false));
	KT1_CHECK(PreyOf(false, 3, true, false) < PreyOf(false, 2, true, true));
	KT1_CHECK(PreyOf(false, 1, false, false) == Prey::Other);
}
