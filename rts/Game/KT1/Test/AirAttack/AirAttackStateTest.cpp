/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 core cases of the rule AirAttack (mov_gunship_circle, mov_air_pass): by hand from the Lua.
#include "Game/KT1/Core/AirAttack/AirAttackState.h"
#include "Game/KT1/Core/Registry/SaveWalk.h"
#include "Game/KT1/Test/KT1Test.h"

namespace AA = KT1::Core::AirAttack;
namespace Registry = KT1::Core::Registry;

KT1_CASE("AIRATTACK-SIDE", "CMB-019 R2: the side it already moves to; still: +1") {
	KT1_CHECK(AA::Side(0, 0, 0, 10, 0, 0) == 1);
	KT1_CHECK(AA::Side(0, 0, 0, 10, -1, 0) == -1);
	KT1_CHECK(AA::Side(0, 0, 0, 10, 1, 0) == 1);
}
KT1_CASE("AIRATTACK-RADIUS", "the goal circle shrinks as the unit drifts out") {
	KT1_CHECK(AA::GoalRadius(100, 100, 0.25f) == 100);
	KT1_CHECK(AA::GoalRadius(100, 120, 0.25f) == 80);
	KT1_CHECK(AA::GoalRadius(100, 300, 0.25f) == 25);
}
KT1_CASE("AIRATTACK-CIRCLE-ROLL", "MOV-PAR M-7: the circle radius stays in its band of the range, the height within its share") {
	AA::Values v;
	v.minShare = 0.51f;
	v.maxShare = 0.69f;
	v.airShare = 0.65f;
	v.heightShare = 0.24f;
	for (float draw = 0; draw < 1; draw += 0.125f) {
		const float r = AA::CircleRadius(100, draw, false, v), h = AA::CircleHeight(50, draw, v);
		KT1_CHECK(r >= 50 && r <= 70 && h >= 50 * 0.75f && h <= 50 * 1.25f);
		KT1_CHECK(AA::CircleRadius(100, draw, true, v) < r);
	}
}
KT1_CASE("AIRATTACK-PASS", "MOV-016 R4: a close pass, and the drawn factor") {
	KT1_CHECK(AA::Passed(10, 11, 10) && !AA::Passed(10, 10, 10) && !AA::Passed(11, 12, 10));
	KT1_CHECK(AA::Draw(0.5f, 3) == 2 && AA::Draw(0.9f, 1) == 1);
	AA::Pass p;
	KT1_CHECK(!AA::GivesBack(p, 10, 30));
	p.attacked = true;
	p.lastAt = 10;
	KT1_CHECK(AA::GivesBack(p, 70, 30) && !AA::GivesBack(p, 71, 30));
}
KT1_CASE("AIRATTACK-SAVE", "the saved state comes back") {
	AA::State s, t;
	s.circleDefs[3] = {50, -1, 4, 9};
	s.circles[7].target = 8;
	s.passDefs[4] = {1, 2, 3, true};
	s.passes[9].tag = 12;
	Registry::Writer w;
	Registry::WalkOut a(w);
	a(s);
	Registry::Reader r(w.Bytes());
	Registry::WalkIn b(r);
	b(t);
	KT1_CHECK(b.Ok() && t.circleDefs[3].reacquire == 9 && t.circles[7].target == 8 && t.passDefs[4].hold && t.passes[9].tag == 12);
}
