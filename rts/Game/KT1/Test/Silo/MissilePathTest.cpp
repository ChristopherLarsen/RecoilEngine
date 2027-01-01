/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Silo core cases: a missile's own path (MissilePath.h). Expected times: the original's measured flights where there is one,
// else worked out beside the engine from the original's scripts (QA/2026-12-22/parity-rules/silo_path.py).

#include <algorithm>
#include <cmath>

#include "Game/KT1/Core/Registry/SaveWalk.h"
#include "Game/KT1/Core/Silo/MissilePath.h"
#include "Game/KT1/Test/KT1Test.h"

namespace {
using namespace KT1::Core::Silo;
constexpr float MU = 8.0f, RATES[] = {30.0f, 10.0f};
float Sin(float a) { return std::sin(a); }
float Cos(float a) { return std::cos(a); }
float Atan2(float y, float x) { return std::atan2(y, x); }
const Trig TRIG = {Sin, Cos, Atan2};

Def Launcher(float start, float top) {
	Def d;
	d.flight.accel = 3.0f;
	d.flight.top = top;
	d.flight.start = start;
	d.zigMu = 1.0f;
	return d;
}
Def Human() {   // PARITY:faf TIFMissileCruise01
	Def d = Launcher(10, 14);
	d.flight.launchTicks = 10; d.flight.launchTurn = 30;
	d.flight.heightFactor = 11; d.flight.minHeight = 10; d.flight.boostAngle = 30;
	return d;
}
Def SlowsDown() {   // PARITY:faf SIFLaanseTacticalMissile04
	Def d = Launcher(14, 16);
	d.flight.launchTicks = 9; d.flight.launchTurn = 20;
	d.flight.heightFactor = 11; d.flight.minHeight = 5; d.flight.boostAngle = 30;
	d.flight.endSpeed = 12.0f; d.flight.endDistance = 30.0f;
	return d;
}
Def Weaves() {   // PARITY:faf AIFMissileTactical01
	Def d = Launcher(5, 12);
	d.flight.angle = 10; d.flight.boostAngle = 20;
	d.zigMu = 4.0f;
	return d;
}
float drawn = 0.5f;   // what Random gives
int32_t draws = 0;
float Random() { ++draws; return drawn; }
Missile Fired(const Def& d, Kind kind, float distance, float fps, float ground = 0, RandomFn random = nullptr) {
	Missile m;
	m.kind = static_cast<int32_t>(kind);
	m.launchFrame = 100;
	m.sx = 80;
	m.x = 80 + distance * MU;
	m.y = ground;
	Route(m, d, TRIG, fps, MU, random);
	return m;
}
float Seconds(const Missile& m, float fps) { return static_cast<float>(m.hitFrame - m.launchFrame) / fps; }
float Top(const Missile& m) { return *std::max_element(m.up.begin(), m.up.end()) / MU; }
bool Near(float a, float b, float slack) { return std::fabs(a - b) <= slack; }
}

KT1_CASE("SILO-PATH-MEASURED", "SPC-004 R2, SPC-002 R1: flight times against the original's measured ones: 9.4 s over 100, 9.9 s over 110; strategic 14.7 s over 60") {
	for (const float fps : RATES) {
		KT1_CHECK(Near(Seconds(Fired(Human(), Kind::Tactical, 100, fps), fps), 9.4f, 0.5f));
		KT1_CHECK(Near(Seconds(Fired(Human(), Kind::Tactical, 110, fps), fps), 9.9f, 0.3f));
		KT1_CHECK(Near(Seconds(Fired(Launcher(0, 30), Kind::Strategic, 60, fps), fps), 14.7f, 0.2f));
	}
}

KT1_CASE("SILO-PATH-KINDS", "each launcher's missile has its own time and height over the same distance") {
	const struct { Def d; float seconds, top; } rows[] = {{Human(), 9.7f, 31}, {Launcher(10, 12), 10.5f, 22}, {Weaves(), 9.9f, 5}, {SlowsDown(), 9.2f, 28}};
	for (const auto& r : rows) {
		const Missile m = Fired(r.d, Kind::Tactical, 110, 30);
		KT1_CHECK(Near(Seconds(m, 30), r.seconds, 0.25f));
		KT1_CHECK(Near(Top(m), r.top, 1.5f));
		KT1_CHECK_EQ(m.up.back(), 0.0f);
	}
}

KT1_CASE("SILO-PATH-DRAW", "PARITY:faf lua/terranprojectiles.lua:318-331: each missile draws its launch (10 steps, 2 to either side, whole), first turn, boost angle and height once, evenly; without spreads nothing is drawn") {
	const auto human = [](float side) {   // the def at that end of its spreads: -1, 0 or 1
		Def d = Human();
		d.flight.launchTicks += 2 * side; d.flight.launchTurn += 2 * side; d.flight.boostAngle += 5 * side;
		d.flight.heightFactor += 0.5f * side; d.flight.minHeight += side;
		return d;
	};
	Def d = Human();
	d.flight.launchTicksRange = 2; d.flight.launchTurnRange = 2; d.flight.boostAngleRange = 5;
	d.flight.heightFactorRange = 0.5f; d.flight.minHeightRange = 1;
	for (const float side : {-1.0f, 0.0f, 1.0f}) {
		drawn = (side + 1) / 2;
		draws = 0;
		const Missile m = Fired(d, Kind::Tactical, 110, 30, 0, Random), want = Fired(human(side), Kind::Tactical, 110, 30);
		KT1_CHECK_EQ(draws, 5);
		KT1_CHECK(m.way == want.way && m.up == want.up && m.hitFrame == want.hitFrame);
	}
	KT1_CHECK(Fired(human(-1), Kind::Tactical, 110, 30).up != Fired(human(1), Kind::Tactical, 110, 30).up);
	draws = 0;
	KT1_CHECK(Fired(Human(), Kind::Tactical, 110, 30, 0, Random).up == Fired(Human(), Kind::Tactical, 110, 30).up && draws == 0);
	KT1_CHECK(Fired(d, Kind::Tactical, 110, 30).up == Fired(Human(), Kind::Tactical, 110, 30).up);
	State s, t;   // a launcher loaded from a save spreads its missiles as before
	s.defs = {d};
	KT1::Core::Registry::Writer w;
	KT1::Core::Registry::WalkOut out(w);
	out(s);
	KT1::Core::Registry::Reader r(w.Bytes());
	KT1::Core::Registry::WalkIn in(r);
	in(t);
	KT1_CHECK(in.Ok() && r.AtEnd());
	const FlightDef& f = t.defs[0].flight;
	KT1_CHECK(f.launchTicksRange == 2 && f.launchTurnRange == 2 && f.heightFactorRange == 0.5f && f.minHeightRange == 1 && f.boostAngleRange == 5);
}

KT1_CASE("SILO-PATH-STRATEGIC", "PARITY:faf NukeProjectile: straight up over its silo for 7.5 s, over the ground after that, down on the target; its top speed is never reached") {
	const Missile m = Fired(Launcher(0, 30), Kind::Strategic, 410, 10);
	KT1_CHECK(Near(WayAt(m, 175, 10), 0, 1e-4f));
	KT1_CHECK(Near(*HeightAt(m, 175, 10) / MU, 84.4f, 0.5f));
	KT1_CHECK(WayAt(m, 200, 10) > 0.07f && WayAt(m, 200, 10) < 0.13f);
	KT1_CHECK(Near(Top(m), 115, 2));
	KT1_CHECK(Near(Seconds(m, 10), 27.5f, 0.3f));
	const Missile fast = Fired(Launcher(0, 40), Kind::Strategic, 410, 10);
	KT1_CHECK_EQ(fast.hitFrame, m.hitFrame);
	KT1_CHECK(Seconds(Fired(Launcher(0, 30), Kind::Strategic, 0, 10), 10) < 150);   // on its own silo: it comes down again
}

KT1_CASE("SILO-PATH-PLACE", "a missile on its path starts at its launcher, ends on its target at the hit, is never far from the line of its share, and saves") {
	const Def d = Human();
	Missile m = Fired(d, Kind::Tactical, 150, 30, 40);
	float x = 0, z = 0;
	PositionAt(m, 100, 0, 30, MU, Sin, x, z);
	KT1_CHECK(x == 80 && z == 0);
	PositionAt(m, m.hitFrame, 0, 30, MU, Sin, x, z);
	KT1_CHECK(x == m.x && z == 0);
	KT1_CHECK_EQ(m.up.back(), 40.0f);
	float last = 80;
	for (int32_t f = 101; f < m.hitFrame; ++f) {   // no jumps: its top speed, and a little at the last step onto the target
		PositionAt(m, f, 0, 30, MU, Sin, x, z);
		KT1_CHECK(x - last <= 17.0f * MU / 30 && x - last > -0.05f);
		last = x;
	}
	State s;
	s.defs = {d};
	s.all[4] = m;
	KT1::Core::Registry::Writer w;
	KT1::Core::Registry::WalkOut out(w);
	out(s);
	KT1::Core::Registry::Reader r(w.Bytes());
	State t;
	KT1::Core::Registry::WalkIn in(r);
	in(t);
	KT1_CHECK(in.Ok() && r.AtEnd());
	KT1_CHECK(t.all.at(4).way == m.way && t.all.at(4).up == m.up);
	KT1_CHECK(t.defs[0].flight.Set() && *t.defs[0].flight.top == 14.0f && t.defs[0].flight.boostAngle == 30.0f);
}

KT1_CASE("SILO-PATH-NONE", "a def without flight values keeps the straight line and its hit frame") {
	Missile m;
	m.launchFrame = 10; m.hitFrame = 20;
	m.x = 100;
	KT1_CHECK(!Route(m, Def(), TRIG, 10, MU));
	KT1_CHECK(m.way.empty() && m.hitFrame == 20 && !HeightAt(m, 15, 10));
	KT1_CHECK_EQ(WayAt(m, 15, 10), 0.5f);
}

KT1_CASE("SILO-PATH-TURNED", "a missile split or sent back goes straight on from the height it has; split children push on to their own speed") {
	Def d = Launcher(10, 12);
	d.splitDamage = 10.0f;
	d.flight.splitSpeed = 18.0f;
	d.flight.splitAccel = 9.0f;
	Missile m = Fired(d, Kind::Tactical, 100, 10);
	const float height = *HeightAt(m, 140, 10);
	const float at = m.x - 50 * MU;
	const std::vector<Missile> kids = SplitChildren(m, d, 140, at, 0, 8, 10, MU);
	KT1_CHECK(kids.size() == 3);
	for (const Missile& c : kids) {
		KT1_CHECK_EQ(c.hitFrame, 169);   // 50 to go: 0.67 s and 10 from 12 to 18, then 40 at 18
		KT1_CHECK_EQ(HeightAt(c, 140, 10).value_or(-1.0f), height);
		KT1_CHECK_EQ(HeightAt(c, 169, 10).value_or(-1.0f), 0.0f);
	}
	Def rd;
	rd.redirectRange = 30.0f;
	rd.redirectTactical = true;
	KT1_CHECK(RedirectBack(m, rd, 140, at, 0, at, 0, 80, 0, 12, 10, MU));
	KT1_CHECK_EQ(HeightAt(m, 140, 10).value_or(-1.0f), height);
	KT1_CHECK_EQ(HeightAt(m, m.hitFrame, 10).value_or(-1.0f), 0.0f);
	float x = 0, z = 0;
	PositionAt(m, m.hitFrame, 0, 10, MU, Sin, x, z);
	KT1_CHECK(x == 80 && z == 0);
}

KT1_CASE("SILO-PATH-LEAVE", "a launcher that moved since the order: the missile starts at its tube, ends on the target, and keeps its times") {
	Missile m = Fired(Launcher(0, 40), Kind::Strategic, 200, 30);
	const Missile told = m;
	m.waits = true;
	Leave(m, 104, 11, 30, MU);
	KT1_CHECK(!m.waits && m.sx == 104 && m.sy == 11 && m.sz == 30);
	KT1_CHECK(m.hitFrame == told.hitFrame && m.way == told.way);
	KT1_CHECK(Near(m.up.front(), told.up.front() + 11, 0.01f) && m.up.back() == told.up.back());
	KT1_CHECK(Near(m.dist, Dist(104, 30, m.x, m.z) / MU, 0.001f));
	float x, z;
	PositionAt(m, m.launchFrame, 0, 30, MU, Sin, x, z);
	KT1_CHECK(x == 104 && z == 30);
	PositionAt(m, m.hitFrame, 0, 30, MU, Sin, x, z);
	KT1_CHECK(x == m.x && z == m.z);
}

KT1_CASE("SILO-TUBES", "PARITY: launches take the tubes in turn; after 30 s idle the first again; both are saved") {
	for (const float fps : RATES) {
		SiloUnit s;
		const int32_t second = static_cast<int32_t>(fps);
		KT1_CHECK_EQ(NextTube(s, 100 * second, fps), 0);
		KT1_CHECK_EQ(NextTube(s, 101 * second, fps), 1);
		KT1_CHECK_EQ(NextTube(s, 131 * second, fps), 2);
		KT1_CHECK_EQ(NextTube(s, 161 * second + 1, fps), 0);
	}
	State a, b;
	a.silos[5].tube = 3;
	a.silos[5].firedAt = 77;
	a.all[1].tube = 1;
	a.all[1].waits = true;
	KT1::Core::Registry::Writer w;
	KT1::Core::Registry::WalkOut out(w);
	out(a);
	KT1::Core::Registry::Reader r(w.Bytes());
	KT1::Core::Registry::WalkIn in(r, SAVE_VERSION);
	in(b);
	KT1_CHECK(in.Ok() && b.silos[5].tube == 3 && b.silos[5].firedAt == 77 && b.all[1].tube == 1 && b.all[1].waits);
}
