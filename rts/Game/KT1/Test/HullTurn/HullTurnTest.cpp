/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Core/HullTurn/HullTurnCore.h, engine-free: the cases of cmb_hullturn.lua's Update (REQ MOV-005 v4 R6, R7).

#include "../KT1Test.h"

#include <cmath>

#include "Game/KT1/Core/Common/Rate.h"
#include "Game/KT1/Core/HullTurn/HullTurnCore.h"

using namespace KT1::Core::HullTurn;

namespace {
	float A2(float y, float x) { return std::atan2(y, x); }
	float S(float a) { return std::sin(a); }
	float C(float a) { return std::cos(a); }
	const Trig TRIG = {A2, S, C, static_cast<float>(3.14159265358979323846)};

	Params P() {
		Params p;
		p.rest = 1.5f / 30;   // the config's 1.5 elmos per second at 30 steps
		p.done = 1e-3f;
		p.axis = 1e-4f;
		return p;
	}

	// one fixed weapon (arc 0, tolerance 2 degrees), range 300, turn step 0.05 rad
	DefSpec Fixed(bool hover = false) {
		DefSpec s;
		s.step = 0.05f;
		s.hover = hover;
		s.weapons = 1;
		s.w[0] = {0.0f, 2 * TRIG.pi / 180};
		return s;
	}

	// at the origin facing +z (a quarter-step off the axis), idle, fire at will, its weapon targeting (tx, tz)
	View Idle(float tx, float tz) {
		View v;
		v.fireState = 2;
		v.dx = std::sin(0.3f); v.dz = std::cos(0.3f);
		v.weapons = 1;
		v.range[0] = 300;
		v.wkind = 1; v.wx = tx; v.wz = tz;
		return v;
	}
}

KT1_RATE_CASE("HULL-R6-TURN", "an idle unit with its target beside it turns towards it by one step per visit") {
	UnitState r; Shared sh;
	const Out o = Update(r, Fixed(), Idle(100, 0), P(), TRIG, sh);
	KT1_CHECK(o.face);
	KT1_CHECK(r.turning);
	KT1_CHECK(std::fabs(o.faceA - (0.3f + 0.05f)) < 1e-6f);   // bearing +x is +90 degrees: turn positive
	KT1_CHECK_EQ(o.freeWrites, 0);
}

KT1_RATE_CASE("HULL-R6-COVERED", "a target already inside the arc causes no turn") {
	UnitState r; Shared sh;
	const Out o = Update(r, Fixed(), Idle(std::sin(0.3f) * 100, std::cos(0.3f) * 100), P(), TRIG, sh);
	KT1_CHECK(!o.face);
	KT1_CHECK(!r.turning);
}

KT1_RATE_CASE("HULL-R6-OUT-OF-RANGE", "a target no weapon reaches causes no turn") {
	UnitState r; Shared sh;
	KT1_CHECK(!Update(r, Fixed(), Idle(1000, 0), P(), TRIG, sh).face);
}

KT1_RATE_CASE("HULL-R6-NOT-INSTALLED", "a weapon an upgrade has yet to bring neither turns the hull nor covers the target; installed, it does") {
	const float deg = TRIG.pi / 180;
	{   // the commander's beam: a narrow arc and the longer reach, beside a gun that cannot reach the target
		DefSpec s = Fixed();
		s.weapons = 2;
		s.w[0] = {TRIG.pi, 2 * deg};
		s.w[1] = {30 * deg, 1 * deg};
		View v = Idle(100, 0);
		v.weapons = 2;
		v.range[0] = 50; v.range[1] = 300;
		v.off[1] = true;
		UnitState r; Shared sh;
		KT1_CHECK(!Update(r, s, v, P(), TRIG, sh).face);
		KT1_CHECK(!r.turning);
		v.off[1] = false;
		const Out o = Update(r, s, v, P(), TRIG, sh);
		KT1_CHECK(o.face && std::fabs(o.faceA - (0.3f + 0.05f)) < 1e-6f);
	}
	{   // the other way round: its full circle does not cover for a fixed gun
		DefSpec s = Fixed();
		s.weapons = 2;
		s.w[1] = {TRIG.pi, 2 * deg};
		View v = Idle(100, 0);
		v.weapons = 2;
		v.range[1] = 300;
		UnitState r; Shared sh;
		KT1_CHECK(!Update(r, s, v, P(), TRIG, sh).face);
		v.off[1] = true;
		KT1_CHECK(Update(r, s, v, P(), TRIG, sh).face);
	}
}

KT1_RATE_CASE("HULL-ORD-002-HOLD", "hold fire never turns") {
	UnitState r; Shared sh;
	View v = Idle(100, 0);
	v.fireState = 0;
	KT1_CHECK(!Update(r, Fixed(), v, P(), TRIG, sh).face);
}

KT1_RATE_CASE("HULL-R6-MOVING", "a ground unit that moves (above the rest speed) or has a move order does not turn") {
	UnitState r; Shared sh;
	View v = Idle(100, 0);
	v.speed = 0.06f;
	KT1_CHECK(!Update(r, Fixed(), v, P(), TRIG, sh).face);
	v.speed = 0;
	v.cmd = Cmd::Moving;
	KT1_CHECK(!Update(r, Fixed(), v, P(), TRIG, sh).face);
}

KT1_RATE_CASE("HULL-R6-ATTACK-GROUND", "an attack order on a ground point is the target, ahead of the weapon's own") {
	UnitState r; Shared sh;
	View v = Idle(std::sin(0.3f) * 100, std::cos(0.3f) * 100);   // the weapon's own target is covered
	v.cmd = Cmd::Attack; v.nparams = 3; v.p1 = -100; v.p3 = 0;    // the order's point is to the left
	const Out o = Update(r, Fixed(), v, P(), TRIG, sh);
	KT1_CHECK(o.face);
	KT1_CHECK(std::fabs(o.faceA - (0.3f - 0.05f)) < 1e-6f);
}

KT1_RATE_CASE("HULL-R6-LAST-STEP", "the last step is only what is left to the arc edge, and a turning unit carries on to it") {
	UnitState r; Shared sh;
	const float b = 0.02f;   // the target 0.02 rad off the hull, the arc 0 and the tolerance 2 degrees: covered
	View v = Idle(std::sin(0.3f + b) * 100, std::cos(0.3f + b) * 100);
	KT1_CHECK(!Update(r, Fixed(), v, P(), TRIG, sh).face);
	r.turning = true;        // but a unit that turned last step goes on to within `done`
	const Out o = Update(r, Fixed(), v, P(), TRIG, sh);
	KT1_CHECK(o.face);
	KT1_CHECK(std::fabs(o.faceA - (0.3f + b)) < 1e-5f);
}

KT1_RATE_CASE("HULL-AXIS", "a heading on an exact axis is kept `axis` short of it, against the turn") {
	Out o;
	Detail::Face(TRIG.pi / 2, 1, P(), TRIG, o);
	KT1_CHECK(o.faceA < TRIG.pi / 2);
	KT1_CHECK(std::fabs(o.faceA - (TRIG.pi / 2 - 1e-4f)) < 1e-6f);
	Detail::Face(0, -1, P(), TRIG, o);
	KT1_CHECK(std::fabs(o.faceA - 1e-4f) < 1e-7f);
}

KT1_RATE_CASE("HULL-WRAP", "bearings wrap into [-pi, pi)") {
	KT1_CHECK(std::fabs(Wrap(3 * TRIG.pi / 2, TRIG) + TRIG.pi / 2) < 1e-5f);
	KT1_CHECK(std::fabs(Wrap(-3 * TRIG.pi / 2, TRIG) - TRIG.pi / 2) < 1e-5f);
	KT1_CHECK(std::fabs(Wrap(0.25f, TRIG) - 0.25f) < 1e-6f);
}

KT1_RATE_CASE("HULL-R7-TRACK", "a hover unit under a move order takes the hull and turns towards a target out of its arcs") {
	UnitState r; Shared sh;
	View v = Idle(100, 0);
	v.cmd = Cmd::Moving; v.nparams = 3; v.p1 = 0; v.p3 = 500;
	v.speed = 1; v.vx = 0; v.vz = 1;
	const Out o = Update(r, Fixed(true), v, P(), TRIG, sh);
	KT1_CHECK_EQ(o.freeWrites, 1);
	KT1_CHECK(o.free[0]);
	KT1_CHECK(r.free);
	KT1_CHECK(o.face);
	KT1_CHECK(r.turning);
}

KT1_RATE_CASE("HULL-R7-RETURN", "with nothing to track the hull turns back to the travel direction, then is handed back") {
	UnitState r; Shared sh;
	r.free = true;
	View v = Idle(0, 0);
	v.wkind = 0;
	v.cmd = Cmd::Moving; v.nparams = 3; v.p1 = 0; v.p3 = 500;
	v.speed = 1; v.vx = 0; v.vz = 1;   // travelling along +z; the hull is 0.3 rad off
	Out o = Update(r, Fixed(true), v, P(), TRIG, sh);
	KT1_CHECK(o.face);
	KT1_CHECK(std::fabs(o.faceA - (0.3f - 0.05f)) < 1e-6f);
	KT1_CHECK(r.free);
	v.dx = std::sin(0.01f); v.dz = std::cos(0.01f);   // within one step: face the route and hand back
	o = Update(r, Fixed(true), v, P(), TRIG, sh);
	KT1_CHECK(o.face);
	KT1_CHECK_EQ(o.freeWrites, 1);
	KT1_CHECK(!o.free[0]);
	KT1_CHECK(!r.free);
}

KT1_RATE_CASE("HULL-R7-OTHER-ORDER", "any other order hands the hull back at once") {
	UnitState r; Shared sh;
	r.free = true;
	View v = Idle(100, 0);
	v.cmd = Cmd::Other;
	const Out o = Update(r, Fixed(true), v, P(), TRIG, sh);
	KT1_CHECK(!o.face);
	KT1_CHECK_EQ(o.freeWrites, 1);
	KT1_CHECK(!r.free);
}

KT1_RATE_CASE("HULL-SWITCH-LATCH", "recheck 03-112: a unit without a ground move type is skipped for that visit; the switch stays on for the others") {
	UnitState r; Shared sh;
	View v = Idle(100, 0);
	v.cmd = Cmd::Moving;
	v.groundMoveType = false;
	Update(r, Fixed(true), v, P(), TRIG, sh);
	KT1_CHECK(sh.switchOK);
	KT1_CHECK(!r.free);
	UnitState r2;
	View v2 = Idle(100, 0);
	v2.cmd = Cmd::Moving;
	const Out o2 = Update(r2, Fixed(true), v2, P(), TRIG, sh);
	KT1_CHECK_EQ(o2.freeWrites, 1);
	KT1_CHECK(r2.free);
}

KT1_RATE_CASE("HULL-DUE", "a resting unit is visited every 0.1 s, phased by id; a turning one every step") {
	const int sps = testCase.StepsPerSecond();
	KT1::Core::Rate::SetStepsPerSecond(sps);
	const int32_t every = KT1::Core::Rate::Every(0.1);
	KT1_CHECK_EQ(every, sps == 30 ? 3 : 1);
	UnitState r;
	int visits = 0;
	for (int f = 0; f < sps; ++f) visits += Due(r, f, 7, every) ? 1 : 0;
	KT1_CHECK_EQ(visits, sps / every);
	r.turning = true;
	KT1_CHECK(Due(r, 1, 7, every));
}

KT1_RATE_CASE("HULL-06-077-REAR", "port 06-077: a stern weapon's arc sits on its centre; the hull turns its stern to the target") {
	DefSpec s = Fixed();
	s.w[0] = {0.3f, 2 * TRIG.pi / 180, TRIG.pi};   // 0.3 rad each side of the stern
	{   // target astern, inside the stern arc: no turn
		UnitState r; Shared sh;
		const float a = 0.3f + TRIG.pi - 0.1f;
		const Out o = Update(r, s, Idle(std::sin(a) * 100, std::cos(a) * 100), P(), TRIG, sh);
		KT1_CHECK(!o.face && !r.turning);
	}
	{   // target a little to port of the bow: the stern swings round the short way, the hull turns negative
		UnitState r; Shared sh;
		const float a = 0.3f + 0.2f;
		const Out o = Update(r, s, Idle(std::sin(a) * 100, std::cos(a) * 100), P(), TRIG, sh);
		KT1_CHECK(o.face && r.turning);
		KT1_CHECK(std::fabs(o.faceA - (0.3f - 0.05f)) < 1e-6f);
	}
	{   // the same target with a bow arc: covered at once (the old behaviour)
		UnitState r; Shared sh;
		DefSpec bow = Fixed();
		bow.w[0] = {0.3f, 2 * TRIG.pi / 180, 0.0f};
		const float a = 0.3f + 0.2f;
		const Out o = Update(r, bow, Idle(std::sin(a) * 100, std::cos(a) * 100), P(), TRIG, sh);
		KT1_CHECK(!o.face);
	}
}

namespace {
	// a full-yaw weapon slaved to the body with a 10 degree arc (the original's SlavedToBody, SlavedToBodyArcRange 10)
	DefSpec Slaved() {
		DefSpec s = Fixed();
		s.w[0] = {TRIG.pi, 2 * TRIG.pi / 180, 0.0f, true, 10 * TRIG.pi / 180};
		return s;
	}
	View SlavedAt(float bearing) {   // bearing from the hull's front (0.3 rad), radians
		View v = Idle(std::sin(0.3f + bearing) * 100, std::cos(0.3f + bearing) * 100);
		v.sw = 0; v.swx = v.wx; v.swz = v.wz;
		return v;
	}
}

KT1_RATE_CASE("HULL-SLAVED-ENTER", "SlavedToBody: a target past the arc turns the body, though the turret could reach it") {
	UnitState r; Shared sh;
	const float deg = TRIG.pi / 180;
	Out o = Update(r, Slaved(), SlavedAt(8 * deg), P(), TRIG, sh);   // inside the 10 degree arc: no turn
	KT1_CHECK(!o.face && !r.slavedTurn);
	o = Update(r, Slaved(), SlavedAt(40 * deg), P(), TRIG, sh);      // past it: a step towards
	KT1_CHECK(o.face && r.slavedTurn && r.turning);
	KT1_CHECK(std::fabs(o.faceA - (0.3f + 0.05f)) < 1e-6f);
	o = Update(r, Slaved(), SlavedAt(-40 * deg), P(), TRIG, sh);     // the other side: the other way
	KT1_CHECK(o.face && std::fabs(o.faceA - (0.3f - 0.05f)) < 1e-6f);
}

KT1_RATE_CASE("HULL-SLAVED-HYSTERESIS", "SlavedToBody: a started turn carries on inside the arc and ends inside half of it") {
	UnitState r; Shared sh;
	const float deg = TRIG.pi / 180;
	Update(r, Slaved(), SlavedAt(40 * deg), P(), TRIG, sh);
	Out o = Update(r, Slaved(), SlavedAt(8 * deg), P(), TRIG, sh);   // inside 10, outside 5: still turning
	KT1_CHECK(o.face && r.slavedTurn);
	KT1_CHECK(std::fabs(o.faceA - (0.3f + 0.05f)) < 1e-6f);
	o = Update(r, Slaved(), SlavedAt(2 * 0.0174533f), P(), TRIG, sh);   // inside 5: stops
	KT1_CHECK(!o.face && !r.slavedTurn && !r.turning);
	o = Update(r, Slaved(), SlavedAt(8 * deg), P(), TRIG, sh);       // a stopped hull waits for the full arc again
	KT1_CHECK(!o.face);
}

KT1_RATE_CASE("HULL-SLAVED-LAST-STEP", "SlavedToBody: the last step is only what is left to the target") {
	UnitState r; Shared sh;
	r.slavedTurn = true;
	// a 3 degree arc: its half (0.026) is under the 0.05 step, so 0.03 left still turns, by only 0.03
	// (with the 10 degree arc the turn ends at 0.087 left, before a short last step can happen)
	DefSpec narrow = Slaved();
	narrow.w[0].slavedArc = 3 * TRIG.pi / 180;
	const Out o = Update(r, narrow, SlavedAt(0.03f), P(), TRIG, sh);
	KT1_CHECK(o.face && std::fabs(o.faceA - 0.33f) < 1e-6f);
}

KT1_RATE_CASE("HULL-SLAVED-LIMITS", "SlavedToBody: no turn moving, on hold fire, with an arc of 180, or with no slaved target") {
	const float deg = TRIG.pi / 180;
	{ UnitState r; Shared sh; View v = SlavedAt(40 * deg); v.speed = 1; KT1_CHECK(!Update(r, Slaved(), v, P(), TRIG, sh).face); }
	{ UnitState r; Shared sh; View v = SlavedAt(40 * deg); v.fireState = 0; KT1_CHECK(!Update(r, Slaved(), v, P(), TRIG, sh).face); }
	{ UnitState r; Shared sh; DefSpec s = Slaved(); s.w[0].slavedArc = TRIG.pi; KT1_CHECK(!Update(r, s, SlavedAt(40 * deg), P(), TRIG, sh).face); }
	{   // a limited arc with no slaved target keeps the arc rule
		UnitState r; Shared sh; r.slavedTurn = true;
		View v = Idle(100, 0);
		const Out o = Update(r, Fixed(), v, P(), TRIG, sh);
		KT1_CHECK(o.face && !r.slavedTurn);
	}
}

namespace {
	constexpr float START_DEG = 1;   // DESIGN: the config's attack_start_deg
	float Deg(float d) { return d * TRIG.pi / 180; }
	Params AttackParams() { Params p = P(); p.attackStart = Deg(START_DEG); return p; }

	// bow and stern guns slaved to the body, as the ships have them, and an attack angle of 60 degrees; step 0.05 rad
	DefSpec Warship(float angleDeg = 60) {
		DefSpec s;
		s.step = 0.05f;
		s.attackAngle = Deg(angleDeg);
		s.weapons = 2;
		s.w[0] = {Deg(150), Deg(2), 0.0f, true, Deg(145)};
		s.w[1] = {Deg(150), Deg(2), Deg(180), true, Deg(145)};
		return s;
	}
	// its target at `bearing` radians from a hull that faces `head`, 100 away
	View Facing(float head, float bearing) {
		View v = Idle(std::sin(head + bearing) * 100, std::cos(head + bearing) * 100);
		v.dx = std::sin(head); v.dz = std::cos(head);
		v.weapons = 2; v.range[1] = 300;
		v.sw = 0; v.swx = v.wx; v.swz = v.wz;
		return v;
	}
	constexpr float NEVER = 1000;
	// the target's bearing once the hull has stopped; NEVER when it does not within 100 visits
	float Settle(const DefSpec& s, float bearing) {
		UnitState r; Shared sh;
		float head = 0.3f;
		const float line = head + bearing;
		for (int i = 0; i < 100; ++i) {
			const Out o = Update(r, s, Facing(head, line - head), AttackParams(), TRIG, sh);
			if (!o.face) return r.turning ? NEVER : Wrap(line - head, TRIG);
			head = o.faceA;
		}
		return NEVER;
	}
	bool Near(float a, float b) { return std::fabs(a - b) < 2e-3f; }
}

KT1_RATE_CASE("HULL-ATTACK-ANGLE-SETTLE", "AI.AttackAngle: a resting hull stops at its angle off the target, from inside it or past it, on the side it shows") {
	KT1_CHECK(Near(Settle(Warship(), Deg(10)), Deg(60)));     // nearly ahead: turns away
	KT1_CHECK(Near(Settle(Warship(), Deg(-10)), Deg(-60)));
	KT1_CHECK(Near(Settle(Warship(), Deg(150)), Deg(60)));    // well behind: turns in, and not on to the target
	KT1_CHECK(Near(Settle(Warship(), Deg(-150)), Deg(-60)));
	KT1_CHECK(Near(Settle(Warship(90), Deg(10)), Deg(90)));
	KT1_CHECK(Near(Settle(Warship(20), Deg(100)), Deg(20)));
}

KT1_RATE_CASE("HULL-ATTACK-ANGLE-STEP", "AI.AttackAngle: one step a visit, dead ahead takes the positive side, the last step is what is left") {
	{ UnitState r; Shared sh; View v = Facing(0, 0); v.swx = 0; v.swz = 100;
	  const Out o = Update(r, Warship(), v, AttackParams(), TRIG, sh);
	  KT1_CHECK(o.face && r.turning && std::fabs(o.faceA + 0.05f) < 1e-6f); }
	{ UnitState r; Shared sh; const Out o = Update(r, Warship(), Facing(0.3f, Deg(62)), AttackParams(), TRIG, sh);
	  KT1_CHECK(o.face && std::fabs(o.faceA - (0.3f + Deg(2))) < 1e-5f); }
}

KT1_RATE_CASE("HULL-ATTACK-ANGLE-REST", "AI.AttackAngle: a stopped hull stays until it is more than the start angle off, and a turning one goes on") {
	UnitState r; Shared sh;
	KT1_CHECK(!Update(r, Warship(), Facing(0.3f, Deg(60.5f)), AttackParams(), TRIG, sh).face);
	KT1_CHECK(!Update(r, Warship(), Facing(0.3f, Deg(59.5f)), AttackParams(), TRIG, sh).face);
	KT1_CHECK(Update(r, Warship(), Facing(0.3f, Deg(62)), AttackParams(), TRIG, sh).face);
	KT1_CHECK(Update(r, Warship(), Facing(0.3f, Deg(60.5f)), AttackParams(), TRIG, sh).face);
}

KT1_RATE_CASE("HULL-ATTACK-ANGLE-ORDER", "AI.AttackAngle: under an attack order the ordered target counts, with or without a slaved gun, once a gun reaches it") {
	const float x = std::sin(0.3f) * 100, z = std::cos(0.3f) * 100;   // dead ahead
	const auto order = [](View v, float ox, float oz) { v.cmd = Cmd::Attack; v.nparams = 1; v.p1Unit = true; v.p1x = ox; v.p1z = oz; return v; };
	DefSpec plain = Warship(20);   // the land experimental: no gun is slaved to the body
	plain.w[0].slaved = plain.w[1].slaved = false;
	View v = Facing(0.3f, 0); v.sw = -1;
	{ UnitState r; Shared sh; KT1_CHECK(Update(r, plain, order(v, x, z), AttackParams(), TRIG, sh).face); }
	{ UnitState r; Shared sh; KT1_CHECK(!Update(r, plain, v, AttackParams(), TRIG, sh).face); }   // no order, no slaved gun: the arc rule, and the bow gun covers it
	{ UnitState r; Shared sh; KT1_CHECK(Update(r, Warship(), order(v, x, z), AttackParams(), TRIG, sh).face); }
	{   // out of the guns' reach it does not turn, though a missile launcher reaches
		DefSpec s = Warship();
		s.weapons = 3;
		s.w[2] = {TRIG.pi, Deg(2)};
		View far = order(v, 5 * x, 5 * z);
		far.weapons = 3; far.range[2] = 1000;
		UnitState r; Shared sh;
		KT1_CHECK(!Update(r, s, far, AttackParams(), TRIG, sh).face);
	}
	{   // the ordered target decides, not the one a gun is on
		View w = order(Facing(0.3f, Deg(60)), x, z);
		UnitState r; Shared sh;
		KT1_CHECK(Update(r, Warship(), w, AttackParams(), TRIG, sh).face);
	}
	{   // a point on the ground
		View g = v; g.cmd = Cmd::Attack; g.nparams = 3; g.p1 = x; g.p3 = z;
		UnitState r; Shared sh;
		KT1_CHECK(Update(r, Warship(), g, AttackParams(), TRIG, sh).face);
	}
}

KT1_RATE_CASE("HULL-ATTACK-ANGLE-LIMITS", "AI.AttackAngle: no turn while moving, under a move order or on hold fire; without the angle the slaved arc holds as before") {
	const auto turns = [](const DefSpec& s, const View& v) { UnitState r; Shared sh; return Update(r, s, v, AttackParams(), TRIG, sh).face; };
	const View v = Facing(0.3f, Deg(10));
	KT1_CHECK(turns(Warship(), v));
	{ View m = v; m.speed = 1; KT1_CHECK(!turns(Warship(), m)); }
	{ View m = v; m.cmd = Cmd::Moving; KT1_CHECK(!turns(Warship(), m)); }
	{ View m = v; m.fireState = 0; KT1_CHECK(!turns(Warship(), m)); }
	KT1_CHECK(!turns(Warship(0), v));                          // inside the 145 degree slaved arc
	KT1_CHECK(turns(Warship(0), Facing(0.3f, Deg(150))));
}
