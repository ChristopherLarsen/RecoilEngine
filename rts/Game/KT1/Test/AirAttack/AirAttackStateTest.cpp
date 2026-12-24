/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 core cases of the rule AirAttack (mov_gunship_circle, mov_air_pass): by hand from the Lua.
#include "Game/KT1/Core/AirAttack/AirAttackState.h"
#include "Game/KT1/Core/Common/Rate.h"
#include "Game/KT1/Core/Registry/SaveWalk.h"
#include "Game/KT1/Test/KT1Test.h"

namespace AA = KT1::Core::AirAttack;
namespace Registry = KT1::Core::Registry;

KT1_CASE("AIRATTACK-SIDE", "CMB-019 R2: the side it already moves to; still: +1") {
	KT1_CHECK(AA::Side(0, 0, 0, 10, 0, 0) == 1);
	KT1_CHECK(AA::Side(0, 0, 0, 10, -1, 0) == -1);
	KT1_CHECK(AA::Side(0, 0, 0, 10, 1, 0) == 1);
}
KT1_CASE("AIRATTACK-RING-POINT", "the unit makes for the ring point three map units further round (faf-re CUnitMotion.cpp:3339-3356), so on the ring it only drifts") {
	const auto close = [](float a, float b) { return a - b < 0.05f && b - a < 0.05f; };
	// on the ring at radius 104 (13 map units), 24 elmos ahead: the way there is about 24, either side
	for (const float dir : {1.0f, -1.0f}) {
		const AA::Offset o = AA::RingPoint(0, 104, 104, dir, 24);
		KT1_CHECK(close(o.x * o.x + o.z * o.z, 104 * 104));
		KT1_CHECK(o.x * dir > 23 && o.x * dir < 24 && o.z > 101 && o.z < 102);
	}
	// far out it makes for the ring itself, nearly straight in; right above the target it moves out to the ring
	const AA::Offset out = AA::RingPoint(0, 800, 104, 1, 24);
	KT1_CHECK(out.z > 103 && out.x < 4);
	const AA::Offset over = AA::RingPoint(0, 0, 104, -1, 24);
	KT1_CHECK(over.x == 0 && over.z == -104);
}
KT1_CASE("AIRATTACK-RUN-START", "MO8b: a run starts at the weapon's range or the engage distance, whichever is met first (CUnitAttackTargetTask.cpp:1263-1267)") {
	KT1_CHECK(AA::RunStart(50, 64) == 64);   // UEA0304: weapon 64, EngageDistance 50
	KT1_CHECK(AA::RunStart(50, 90) == 90);   // XSA0402
	KT1_CHECK(AA::RunStart(75, 42) == 75);   // UEA0204
	KT1_CHECK(AA::RunStart(50, 25) == 50);   // UEA0103
	KT1_CHECK(AA::RunStart(50, 0) == 50);    // not given
}
KT1_CASE("N47-HANDOVER", "a gunship circles from its first weapon's range on, or from a longer engage distance, and keeps on round a unit that draws away") {
	const float start = AA::RunStart(AA::ENGAGE_DISTANCE, 22);   // UEA0203: weapon 22 (UEA0203_unit.bp:258), no EngageDistance
	KT1_CHECK(start == 22);
	KT1_CHECK(!AA::HandedOver(22.1f, start, false, false) && AA::HandedOver(22, start, false, false));
	KT1_CHECK(AA::HandedOver(60, start, true, false));      // the same unit, further off by now
	KT1_CHECK(!AA::HandedOver(60, start, true, true));      // another point on the ground
	KT1_CHECK(AA::HandedOver(60, AA::RunStart(60, 22), false, false));
	const auto mode = [](AA::CircleMode m) { return static_cast<int32_t>(m); };
	KT1_CHECK(AA::Attacking(mode(AA::CircleMode::Approach)) && AA::Attacking(mode(AA::CircleMode::Attack)));     // a kill on the way: it picks the next
	KT1_CHECK(!AA::Attacking(mode(AA::CircleMode::Work)) && !AA::Attacking(mode(AA::CircleMode::None)));
}
KT1_CASE("AIRATTACK-CIRCLE-ROLL", "MOV-PAR M-7: the circle radius stays in its band of the range, the height within its share") {
	AA::Values v;
	v.minShare = 0.5f;
	v.maxShare = 0.7f;
	v.airShare = 0.66f;
	v.heightShare = 0.25f;
	for (float draw = 0; draw < 1; draw += 0.125f) {
		const float r = AA::CircleRadius(100, draw, false, v), h = AA::CircleHeight(50, draw, v);
		KT1_CHECK(r >= 50 && r <= 70 && h >= 50 * 0.75f && h <= 50 * 1.25f);
		KT1_CHECK(AA::CircleRadius(100, draw, true, v) < r);
	}
}
KT1_CASE("AIRATTACK-CIRCLE-BAND", "N38: a def with a share band of its own circles in it, any other in the common one") {
	AA::Values v;
	v.minShare = 0.5f;
	v.maxShare = 0.7f;
	AA::CircleDef wide, plain;
	wide.minShare = 0.4f;
	wide.maxShare = 0.9f;
	KT1_CHECK(AA::CircleRadius(100, 0, false, AA::BandOf(wide, v)) == 40 && AA::CircleRadius(100, 1, false, AA::BandOf(wide, v)) == 90);
	KT1_CHECK(AA::CircleRadius(100, 0, false, AA::BandOf(plain, v)) == 50 && AA::CircleRadius(100, 1, false, AA::BandOf(plain, v)) == 70);
	AA::Values own = AA::BandOf(plain, v);   // UEA0305 has no CirclingRadiusVsAirMult: 1, as far from an aircraft as from a tank
	own.airShare = 1.0f;
	KT1_CHECK(AA::CircleRadius(100, 1, true, own) == AA::CircleRadius(100, 1, false, own));
}
KT1_CASE("AIRATTACK-CIRCLE-DIRGATE", "MOV-016 v10: a def that keeps its direction never flips it on a re-roll") {
	KT1_CHECK(AA::NextDir(1, 0.1f, false) == 1);
	KT1_CHECK(AA::NextDir(1, 0.1f, true) == -1);
	KT1_CHECK(AA::NextDir(1, 0.9f, true) == 1);
}
KT1_CASE("AIRATTACK-CIRCLE-MODE", "MOV-016 v10: a build or repair focus circles first, an attack target next, hover-over-attack never") {
	KT1_CHECK(AA::CircleModeOf(false, true, true) == AA::CircleMode::Work);
	KT1_CHECK(AA::CircleModeOf(false, true, false) == AA::CircleMode::Attack);
	KT1_CHECK(AA::CircleModeOf(true, true, true) == AA::CircleMode::None);
	KT1_CHECK(AA::CircleModeOf(false, false, false) == AA::CircleMode::None);
}
KT1_CASE("AIRATTACK-BUILD-BASE", "MOV-016 v10: the build/repair circle sits on the start-turn radius band") {
	AA::Values v;
	v.minShare = 0.51f;
	v.maxShare = 0.69f;
	for (float draw = 0; draw < 1; draw += 0.125f) {
		const float r = AA::CircleRadius(41, draw, false, v);
		KT1_CHECK(r >= 20.9f && r <= 28.3f);
	}
}
KT1_CASE("AIRATTACK-ORBIT-BAND", "RECHECK 03-005: a fixed band keeps the radius inside it") {
	for (float draw = 0; draw < 1; draw += 0.125f) {
		const float r = AA::BandRadius(96, 160, draw);
		KT1_CHECK(r >= 96 && r < 160);
	}
	KT1_CHECK(AA::BandRadius(48, 72, 0) == 48);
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
KT1_CASE("AIRATTACK-BOMBER", "MOV-016 v10: a fighter-bomber on a ground target flies the pass slower, with longer break-off lengths") {
	KT1_CHECK(AA::BomberOn(true, true, false, false));
	const float speed = AA::BomberScale(100, 0.67f, AA::BomberOn(true, true, false, false));
	const float trigger = AA::BomberScale(10, 2.05f, true);
	const float dist = AA::BomberScale(10, 2.95f, true);
	KT1_CHECK(speed > 66.9f && speed < 67.1f && trigger > 20.4f && trigger < 20.6f && dist > 29.4f && dist < 29.6f);
}
KT1_CASE("AIRATTACK-BOMBER-AIR", "MOV-016 v10: against an aircraft the pass is off and every value stands") {
	KT1_CHECK(!AA::BomberOn(true, true, true, false));
	KT1_CHECK(AA::BomberScale(100, 0.67f, AA::BomberOn(true, true, true, false)) == 100);
	KT1_CHECK(AA::BomberScale(10, 2.05f, false) == 10 && AA::BomberScale(10, 2.95f, false) == 10);
}
KT1_CASE("AIRATTACK-BOMBER-OFF", "MOV-016 v10: under a move order, with no target, or not a fighter-bomber the pass is off") {
	KT1_CHECK(!AA::BomberOn(true, true, false, true) && !AA::BomberOn(true, false, false, false) && !AA::BomberOn(false, true, false, false));
	KT1_CHECK(AA::BomberScale(100, 0.67f, AA::BomberOn(true, true, false, true)) == 100);
	KT1_CHECK(AA::BomberScale(100, 0.67f, AA::BomberOn(true, false, false, false)) == 100);
}
KT1_CASE("AIRATTACK-GROUND-CIRCLE", "DS-000125: an attack on the ground is circled like one on a unit, and its point is never taken for a dead unit") {
	KT1_CHECK(AA::AttackCentreOf(true, 1) == AA::AttackCentre::Unit);
	KT1_CHECK(AA::AttackCentreOf(true, 3) == AA::AttackCentre::Ground && AA::AttackCentreOf(true, 4) == AA::AttackCentre::Ground);
	KT1_CHECK(AA::AttackCentreOf(false, 3) == AA::AttackCentre::None);   // a move still parks
	KT1_CHECK(!AA::DiedInCircle(AA::GROUND, true, false) && AA::DiedInCircle(8, true, false) && !AA::DiedInCircle(8, true, true));
	KT1_CHECK(!AA::AttackGone(AA::AttackCentre::Ground, false) && AA::AttackGone(AA::AttackCentre::Unit, false));
}
KT1_CASE("AIRATTACK-SAVE", "the saved state comes back") {
	AA::State s, t;
	s.circleDefs[3] = {50, -1, 4, 9, 41, false, 96, 160, 0.25f, 0.75f};
	s.circles[7].target = 8;
	s.circles[7].mode = 2;
	s.passDefs[4] = {1, 2, 3, true};
	s.passes[9].tag = 12;
	Registry::Writer w;
	Registry::WalkOut a(w);
	a(s);
	Registry::Reader r(w.Bytes());
	Registry::WalkIn b(r);
	b(t);
	KT1_CHECK(b.Ok() && t.circleDefs[3].reacquire == 9 && t.circleDefs[3].startTurn == 41 && !t.circleDefs[3].dirChange && t.circleDefs[3].orbitHi == 160 && t.circleDefs[3].maxShare == 0.75f);
	KT1_CHECK(t.circles[7].target == 8 && t.circles[7].mode == 2 && t.passDefs[4].hold && t.passes[9].tag == 12);
}
KT1_CASE("AIRATTACK-REACQUIRE", "DS-000175: after a kill the player's own orders go first; an idle gunship picks, and its idle AI's order is kept") {
	using R = AA::Reacquire;
	KT1_CHECK(AA::ReacquireOf(0, false, false, false) == R::Pick);
	KT1_CHECK(AA::ReacquireOf(1, true, false, true) == R::Pick);    // the dead target's order is still there
	KT1_CHECK(AA::ReacquireOf(1, true, true, true) == R::Pick);
	KT1_CHECK(AA::ReacquireOf(1, true, true, false) == R::Hold);    // its idle AI chose first
	KT1_CHECK(AA::ReacquireOf(1, true, false, false) == R::Stop);   // the player's next target
	KT1_CHECK(AA::ReacquireOf(1, false, false, true) == R::Stop);   // a move
	KT1_CHECK(AA::ReacquireOf(2, true, false, true) == R::Stop);    // more orders wait
}
KT1_CASE("AIRATTACK-NEXT-TARGET", "DS-000175: the next target is a gun's own normal pick, by the first gun that starts attacks and has one") {
	KT1_CHECK(AA::NextTarget({}) == AA::NONE);
	KT1_CHECK(AA::NextTarget({{true, 5}, {true, 6}}) == 5);
	KT1_CHECK(AA::NextTarget({{true, -1}, {true, 6}}) == 6);     // only the longer gun reaches one
	KT1_CHECK(AA::NextTarget({{false, 5}, {true, 6}}) == 6);     // a gun that starts no attacks does not choose
	KT1_CHECK(AA::NextTarget({{false, 5}, {true, -1}}) == AA::NONE);
	KT1_CHECK(AA::NextTarget({{false, 5}, {false, 6}}) == 5);    // none marked: the first gun
	KT1_CHECK(AA::NextTarget({{false, -2}, {false, 6}}) == AA::NONE);
	KT1_CHECK(AA::NextTarget({{true, 0}}) == 0);                 // unit 0 is a unit
	KT1_CHECK(AA::NextTarget({{false, 5}, {false, 6}}, true) == AA::NONE);   // a transport: only a gun that starts attacks (URA0104 has none)
	KT1_CHECK(AA::NextTarget({{true, 5}, {false, 6}}, true) == 5);           // UEA0104: its riot guns do
}
KT1_CASE("AIRATTACK-SAVE-OLD", "saves 2 to 4 still load: no share band, before 4 no orbit band, and a save-2 circle is round an attack target") {
	AA::State s;
	std::map<int32_t, AA::State::CircleDefV3> d3;
	d3[3].d = {50, -1, 4, 9, 30, false};
	s.circles[7].target = 8;
	s.circles[7].mode = 2;
	Registry::Writer w3;
	Registry::WalkOut a3(w3);
	a3(s.values, d3, s.passDefs, s.circles, s.passes);
	AA::State t;
	Registry::Reader r3(w3.Bytes());
	Registry::WalkIn b3(r3);
	t.LoadV3(b3);
	KT1_CHECK(b3.Ok() && t.circleDefs[3].startTurn == 30 && !t.circleDefs[3].dirChange && t.circleDefs[3].orbitHi == 0 && t.circles[7].mode == 2);
	std::map<int32_t, AA::State::CircleDefV4> d4;
	d4[3].d = {50, -1, 4, 9, 30, false, 96, 160};
	Registry::Writer w4;
	Registry::WalkOut a4(w4);
	a4(s.values, d4, s.passDefs, s.circles, s.passes);
	AA::State q;
	Registry::Reader r4(w4.Bytes());
	Registry::WalkIn b4(r4);
	q.LoadV4(b4);
	KT1_CHECK(b4.Ok() && q.circleDefs[3].orbitHi == 160 && q.circleDefs[3].maxShare == 0 && q.circles[7].mode == 2);
	std::map<int32_t, AA::State::CircleDefV2> d2;
	d2[3].d = {50, -1, 4, 9};
	std::map<int32_t, AA::State::CircleV2> c2;
	c2[7].c.target = 8;
	Registry::Writer w2;
	Registry::WalkOut a2(w2);
	a2(s.values, d2, s.passDefs, c2, s.passes);
	AA::State u;
	Registry::Reader r2(w2.Bytes());
	Registry::WalkIn b2(r2);
	u.LoadV2(b2);
	KT1_CHECK(b2.Ok() && u.circleDefs[3].reacquire == 9 && u.circleDefs[3].startTurn == 41 && u.circleDefs[3].dirChange);
	KT1_CHECK(u.circles[7].target == 8 && u.circles[7].mode == static_cast<int32_t>(AA::CircleMode::Attack));
}

KT1_RATE_CASE("AIRATTACK-WINDOW-RATE", "a dropped attack order is given back for two windows of a second, at both rates") {
	const int32_t sps = testCase.StepsPerSecond(), window = KT1::Core::Rate::Steps(AA::RESUME_WINDOW_S);
	AA::Pass p;
	p.attacked = true;
	p.lastAt = 10;
	KT1_CHECK(AA::GivesBack(p, 10 + 2 * sps, window) && !AA::GivesBack(p, 11 + 2 * sps, window));
}
